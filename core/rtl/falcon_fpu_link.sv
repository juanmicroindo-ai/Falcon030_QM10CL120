//============================================================================
// falcon_fpu_link - pi68k_kernel link (FPGA side) for the 68882 FPU on the Lyra
//
// SAME physical layer and SAME command map as pi68k_kernel (PiLink), so that
// the SAME Lyra can talk to the Minimig and to the Falcon: the Lyra reads
// register 0 (ID) at start-up and dispatches (ID 5068 -> Minimig 68k CPU;
// ID 4650 "FP" -> Falcon FPU service). The ID here is 4650, so the Lyra
// does not take over the CPU: it only serves the FPU mailbox.
//
// PHYSICAL LAYER (same as pi68k_kernel 0400/0411):
//   D[15:0], REQ (host), ACK (FPGA), WR (host), IRQ (FPGA), READY (FPGA).
//   Every CHANGE of REQ = one word (2-phase handshake: xact = req != ack).
//   WR=1: the Lyra drives D. WR=0: the FPGA drives D (valid >=3 cycles before)
//   and copies REQ to ACK (ACK_DLY). The FPGA only drives D with WR=0 at the pin.
//
// COMMANDS (high nibble W[15:12], same as pi68k where applicable):
//   0x0  NOP/resync; a read in command state returns STATUS 5A00
//   0x1  write register W[3:0]     (none writable for now)
//   0x2  read register W[3:0]      (the next transfer is R)
//   0xA  read mailbox word W[8:0]       (the next transfer is R)            [new]
//   0xB  write mailbox word W[8:0]      (the next word is the data)         [new]
//   0xC  read burst from W[8:0]: every following read returns the next mailbox
//        word (auto-incrementing address) until the Lyra writes another word,
//        which is taken as a command                                         [v0.4]
//   0xD  write burst from W[8:0]: the next word is N (1..511) and the N
//        following ones are data for consecutive addresses                   [v0.4]
//   0xE  compact request: the 1st read gives {KIND[2:0], RSEQ[12:0]}, the 2nd CMD and
//        the next ones the operand (+$110...) in order, without the headers   [v0.5]
//   0xF  response: writes STATUS (+$200) = {RSEQ[3:0] of the last 0xE, W[11:0]} in
//        a single word; clears the IRQ                                          [v0.5]
// Bursts avoid turning the bus around on every word (the most expensive part
// on the Lyra) and the command word on every access.
// Read registers: 0 = ID (0x4650), 1 = VERSION, 9 = STATUS (0x5A00).
// IRQ: the Lyra reads it at the pin (pi_irq = mailbox IRQ); not needed in STATUS.
//
// Falcon030 QM10CL120 v7.F. GPL v2 or later.
//============================================================================
`default_nettype none

module falcon_fpu_link #(
	parameter [15:0] ID      = 16'h4650,    // "FP" (the Minimig uses 5068)
	parameter [15:0] VERSION = 16'h0003,    // 2 = 0xC/0xD bursts, 3 = 0xE/0xF
	parameter integer ACK_DLY = 3
)(
	input  wire        clk,
	input  wire        nReset,

	// pi68k physical side (identical to pi68k_kernel)
	input  wire [15:0] pi_d_i,
	output wire [15:0] pi_d_o,
	output wire        pi_d_oe,
	input  wire        pi_req,
	input  wire        pi_wr,
	output reg         pi_ack,
	output wire        pi_irq,
	output wire        pi_ready,

	// Mailbox side (port B of falcon_fpu_mailbox)
	output reg         b_ce,
	output reg         b_we,
	output reg   [8:0] b_addr,
	output wire  [1:0] b_be,
	output reg  [15:0] b_wdata,
	input  wire [15:0] b_rdata,
	input  wire        b_rvalid,
	input  wire        mbox_irq,

	// header of the current request (copy of what the bridge writes)
	input  wire [15:0] h_rseq,
	input  wire  [2:0] h_kind,
	input  wire [15:0] h_cmd
);
	localparam [3:0] ACKD = ACK_DLY;
	localparam [2:0] S_CMD=3'd0, S_RREG=3'd1, S_WREG=3'd2, S_RMBOX=3'd3,
	                 S_RBURST=3'd4, S_WBCNT=3'd5, S_WBURST=3'd6, S_PK=3'd7;

	assign b_be     = 2'b11;
	assign pi_ready = nReset;
	assign pi_irq   = mbox_irq;

	// ---- synchronisation (same as pi68k_kernel) ----
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS; -name DONT_MERGE_REGISTER ON; -name PRESERVE_REGISTER ON" *)
	reg [2:0] req_s;
	(* altera_attribute = "-name SYNCHRONIZER_IDENTIFICATION FORCED_IF_ASYNCHRONOUS; -name DONT_MERGE_REGISTER ON; -name PRESERVE_REGISTER ON" *)
	reg [1:0] wr_s;
	reg [15:0] d_s1, d_s2;
	always @(posedge clk) begin
		if (!nReset) begin
			req_s <= 3'd0; wr_s <= 2'd0; d_s1 <= 16'd0; d_s2 <= 16'd0;
		end else begin
			req_s <= {req_s[1:0], pi_req};
			wr_s  <= {wr_s[0], pi_wr};
			d_s1  <= pi_d_i;
			d_s2  <= d_s1;
		end
	end
	wire req = req_s[2];
	wire wr  = wr_s[1];

	reg [15:0] dout;
	reg        drive, ack_pend, wmbox;
	reg  [3:0] ack_dly;
	reg  [2:0] state;
	reg  [8:0] wb_addr, wb_cnt;
	reg        pk2;                 // 0xE: the 1st word has already gone out
	reg  [3:0] pk_seq;              // RSEQ[3:0] delivered with the 1st word of 0xE
	reg  [3:0] creg;
	reg [15:0] mbox_q;

	wire xact = (req != pi_ack) && !ack_pend;

	// capture of the data read from the mailbox (1 cycle after b_ce)
	always @(posedge clk) if (b_rvalid) mbox_q <= b_rdata;

	always @(posedge clk) begin
		b_ce <= 1'b0;
		b_we <= 1'b0;
		if (!nReset) begin
			state <= S_CMD; ack_pend <= 1'b0; drive <= 1'b0; pi_ack <= 1'b0;
			wmbox <= 1'b0; pk2 <= 1'b0; pk_seq <= 4'd0;
		end else begin
			if (wr) drive <= 1'b0;
			if (xact) begin
				ack_pend <= 1'b1;
				ack_dly  <= wr ? 4'd0 : ACKD;
				if (wr) begin                                   // ---- the Lyra writes a word
					drive <= 1'b0;
					case (state)
					S_CMD, S_RBURST, S_PK: begin
						creg <= d_s2[3:0];
						case (d_s2[15:12])
						4'h2: state <= S_RREG;                  // read register
						4'h1: begin wmbox <= 1'b0; state <= S_WREG; end // write register
						4'hA: begin                             // read mailbox
							b_ce <= 1'b1; b_we <= 1'b0; b_addr <= d_s2[8:0];
							state <= S_RMBOX;
						end
						4'hB: begin                             // write mailbox
							wmbox <= 1'b1; b_addr <= d_s2[8:0]; state <= S_WREG;
						end
						4'hC: begin                             // read burst
							b_ce <= 1'b1; b_we <= 1'b0; b_addr <= d_s2[8:0];
							state <= S_RBURST;
						end
						4'hD: begin                             // write burst: N follows
							wb_addr <= d_s2[8:0]; state <= S_WBCNT;
						end
						4'hE: begin                             // compact request
							b_ce <= 1'b1; b_we <= 1'b0; b_addr <= 9'h088;
							pk2 <= 1'b0; state <= S_PK;
						end
						4'hF: begin                             // response: STATUS in one word
							b_ce <= 1'b1; b_we <= 1'b1; b_addr <= 9'h100;
							b_wdata <= {pk_seq, d_s2[11:0]}; state <= S_CMD;
						end
						default: state <= S_CMD;                // 0x0 NOP/resync: stay in CMD
						endcase
					end
					S_WREG: begin                               // S_WREG (reg) or S_WMBOX (wmbox)
						if (wmbox) begin
							b_ce <= 1'b1; b_we <= 1'b1; b_wdata <= d_s2;
						end
						// writable registers: none for now
						wmbox <= 1'b0;
						state <= S_CMD;
					end
					S_WBCNT: begin
						wb_cnt <= d_s2[8:0];
						state  <= (d_s2[8:0] == 9'd0) ? S_CMD : S_WBURST;
					end
					S_WBURST: begin
						b_ce <= 1'b1; b_we <= 1'b1; b_addr <= wb_addr; b_wdata <= d_s2;
						wb_addr <= wb_addr + 1'b1;
						wb_cnt  <= wb_cnt - 1'b1;
						if (wb_cnt == 9'd1) state <= S_CMD;
					end
					default: state <= S_CMD;
					endcase
				end else begin                                  // ---- the Lyra reads a word
					drive <= 1'b1;
					case (state)
					S_RREG: begin
						case (creg)
						4'h0:    dout <= ID;
						4'h1:    dout <= VERSION;
						4'h9:    dout <= 16'h5A00;              // STATUS
						default: dout <= 16'hFFFF;
						endcase
						state <= S_CMD;
					end
					S_RMBOX: begin dout <= mbox_q; state <= S_CMD; end
					S_PK: begin
						pk2 <= 1'b1;
						if (!pk2) begin dout <= {h_kind, h_rseq[12:0]}; pk_seq <= h_rseq[3:0]; end
						else begin dout <= h_cmd; state <= S_RBURST; end
					end
					S_RBURST: begin                             // current word, and the next one is requested
						dout <= mbox_q;
						b_ce <= 1'b1; b_we <= 1'b0; b_addr <= b_addr + 1'b1;
					end
					default: begin dout <= 16'h5A00; state <= S_CMD; end // read in CMD = STATUS
					endcase
				end
			end else if (ack_pend) begin
				if (ack_dly != 4'd0) ack_dly <= ack_dly - 1'b1;
				else begin
					pi_ack   <= req;
					ack_pend <= 1'b0;
				end
			end
		end
	end

	assign pi_d_o  = dout;
	assign pi_d_oe = drive & ~pi_wr;

endmodule

`default_nettype wire
