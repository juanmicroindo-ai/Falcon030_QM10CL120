//============================================================================
// Falcon030 for Poseidon - MiSTer DDR3 port on top of the board's SDRAM
//
// falcon_memarb talks to MiSTer's DDR3: 64-bit words, one outstanding
// command at a time, reads of 1 or 4 words (BURSTCNT) and single-word
// writes with byte enables. This module plays that DDR3 on a 16-bit
// SDRAM, without touching the arbiter.
//
// Two clocks from the same PLL, in phase:
//   clk     32 MHz, system clock (DDRAM_* side)
//   clk_mem 96 MHz, the SDRAM (3 x clk). SDRAM_CLK is clk_mem inverted
//           (driven by the top level through a DDR register of the pin)
//   clk_rd  96 MHz delayed: only captures the read data at the pin. With the
//           inverted clock, at 96 MHz the data window falls ~2.6 ns before
//           the clk_mem edge: clk_rd (6.6 ns delay) captures it and clk_mem
//           takes it 3.8 ns later (see the .sdc)
// As they are exact multiples and in phase, the crossings are synchronous and
// TimeQuest analyses them with 10.4 ns; everything that crosses is registered.
//
// Protocol with the arbiter (the Avalon-like one MiSTer uses):
//   - the command (RD or WE) is accepted on the edge where DDRAM_BUSY is 0;
//   - BUSY stays at 1 until the command ends: for writes until the SDRAM
//     has the data, for reads until the last word;
//   - the words read come out one per cycle with DDRAM_DOUT_READY.
//
// SDRAM: CAS 3, burst of 4 (one 64-bit word = 4 x 16), always with
// auto-precharge, so between commands all banks are closed.
//   64-bit word w[ADDR_BITS-1:0] -> half word hw = {w, 2'b00}
//   (ADDR_BITS 21: 16 MB, the Falcon; 22: all 32 MB, the TT030 with TT-RAM)
//   column = hw[COL_BITS-1:0], bank = hw[COL_BITS+1:COL_BITS], row = rest
// A burst of 4 words is 16 aligned columns: always the same row.
//
// Timing at 96 MHz (10.4 ns): tRCD 2, tRP 2, tRC 7, tRFC 8, tWR 2.
//============================================================================
`default_nettype none

module falcon_sdram #(
	parameter COL_BITS = 9,          // 9: 32 MB chip (8192 x 512 x 4); 8: 16 MB
	parameter ADDR_BITS = 21,        // 64-bit words used: 21 = 16 MB, 22 = 32 MB
	parameter RD_LAT   = 5,          // clk_mem cycles from the READ command to the data in dq_in
	parameter MEM_HZ   = 96_000_000
) (
	input  wire        clk,
	input  wire        clk_mem,
	input  wire        clk_rd,
	input  wire        init,          // 1 until the PLL locks

	// MiSTer DDR3 side (clk)
	output wire        DDRAM_BUSY,
	input  wire  [7:0] DDRAM_BURSTCNT,
	input  wire [28:0] DDRAM_ADDR,
	output reg  [63:0] DDRAM_DOUT,
	output reg         DDRAM_DOUT_READY,
	input  wire        DDRAM_RD,
	input  wire [63:0] DDRAM_DIN,
	input  wire  [7:0] DDRAM_BE,
	input  wire        DDRAM_WE,

	// pins (clk_mem)
	output reg  [12:0] SDRAM_A,
	inout  wire [15:0] SDRAM_DQ,
	output reg         SDRAM_DQML,
	output reg         SDRAM_DQMH,
	output wire        SDRAM_nWE,
	output wire        SDRAM_nCAS,
	output wire        SDRAM_nRAS,
	output wire        SDRAM_nCS,
	output reg   [1:0] SDRAM_BA,
	output wire        SDRAM_CKE
);

//---------------------------------------------------------------------------
// System side
//---------------------------------------------------------------------------
reg        busy = 1'b0;
wire       ready;                 // the SDRAM has finished its start-up (clk_mem)
reg        ready_s = 1'b0;
assign DDRAM_BUSY = busy | ~ready_s;

reg        req_t = 1'b0;          // toggles with every accepted command
reg [ADDR_BITS-1:0] r_addr;
reg [63:0] r_din;
reg  [7:0] r_be;
reg        r_we;
reg        r_burst;

wire       done_t;                // toggles when the SDRAM finishes (clk_mem)
reg        done_s = 1'b0;         // done_t registered in clk
reg        done_seen = 1'b0;
reg        emit = 1'b0;
reg  [1:0] beat;

(* ramstyle = "logic" *) reg [63:0] rbuf [0:3];            // written in clk_mem, read here

always @(posedge clk) begin
	DDRAM_DOUT_READY <= 1'b0;
	done_s  <= done_t;
	ready_s <= ready;

	if (!busy && ready_s && (DDRAM_RD || DDRAM_WE)) begin
		r_addr  <= DDRAM_ADDR[ADDR_BITS-1:0];
		r_din   <= DDRAM_DIN;
		r_be    <= DDRAM_BE;
		r_we    <= DDRAM_WE;
		r_burst <= DDRAM_RD && (DDRAM_BURSTCNT != 8'd1);
		req_t   <= ~req_t;
		busy    <= 1'b1;
		beat    <= 2'd0;
	end

	if (busy && !emit && done_s != done_seen) begin
		done_seen <= done_s;
		if (r_we) busy <= 1'b0;
		else      emit <= 1'b1;
	end

	if (emit) begin
		DDRAM_DOUT       <= rbuf[beat];
		DDRAM_DOUT_READY <= 1'b1;
		beat             <= beat + 2'd1;
		if (!r_burst || beat == 2'd3) begin
			emit <= 1'b0;
			busy <= 1'b0;
		end
	end
end

//---------------------------------------------------------------------------
// SDRAM side
//---------------------------------------------------------------------------
// nCS, nRAS, nCAS, nWE
localparam [3:0] CMD_NOP   = 4'b0111,
                 CMD_ACT   = 4'b0011,
                 CMD_READ  = 4'b0101,
                 CMD_WRITE = 4'b0100,
                 CMD_PRE   = 4'b0010,
                 CMD_REF   = 4'b0001,
                 CMD_LMR   = 4'b0000;

// mode: sequential burst of 4, CAS 3, burst writes
localparam [12:0] MODE = 13'b000_0_00_011_0_010;

reg [3:0] cmd = CMD_NOP;
assign {SDRAM_nCS, SDRAM_nRAS, SDRAM_nCAS, SDRAM_nWE} = cmd;
assign SDRAM_CKE = 1'b1;

reg [15:0] dq_out;
reg        dq_oe = 1'b0;
assign SDRAM_DQ = dq_oe ? dq_out : 16'bZ;

// Input register with no logic in front: it goes in the pin's own register
// (FAST_INPUT_REGISTER in the .qsf), with clk_rd; then it moves to clk_mem
reg [15:0] dq_rd;
always @(posedge clk_rd) dq_rd <= SDRAM_DQ;
reg [15:0] dq_in;
always @(posedge clk_mem) dq_in <= dq_rd;

localparam [2:0] S_INIT = 3'd0, S_IDLE = 3'd1, S_RD = 3'd2, S_WR = 3'd3, S_WAIT = 3'd4;
reg  [2:0] st = S_INIT;
reg [15:0] cnt = 16'd0;           // step counter within each state
reg  [3:0] istep = 4'd0;

reg        req_s = 1'b0, req_seen = 1'b0;
reg        done_r = 1'b0;
assign done_t = done_r;
reg        ready_r = 1'b0;
assign ready = ready_r;

// copy of the command in this domain (stable since req_t toggles)
reg [ADDR_BITS-1:0] m_addr;
reg [63:0] m_din;
reg  [7:0] m_be;
reg        m_burst;

wire [ADDR_BITS+1:0] hw = {m_addr, 2'b00};
wire [12:0] row  = hw[ADDR_BITS+1 -: (ADDR_BITS - COL_BITS)];
wire  [1:0] bank = hw[COL_BITS +: 2];
wire  [8:0] col0 = hw[COL_BITS-1:0];

// refresh: 8192 rows every 64 ms -> one every 7.8 us; requested every 7 us
localparam integer REF_CYC  = MEM_HZ / 142_857;
localparam integer INIT_CYC = MEM_HZ / 5_000;         // 200 us
reg [10:0] ref_cnt = 11'd0;
reg        ref_due = 1'b0;

wire [1:0] wbeat = cnt[1:0] - 2'd2;   // write data at cnt = 2..5
reg  [4:0] rd_n;                  // half words read
localparam integer RD_FIRST = 2 + RD_LAT;   // cycle in which the first one arrives

always @(posedge clk_mem) begin
	cmd   <= CMD_NOP;
	dq_oe <= 1'b0;
	req_s <= req_t;

	if (ref_cnt == REF_CYC[10:0]) begin
		ref_cnt <= 11'd0;
		ref_due <= 1'b1;
	end else
		ref_cnt <= ref_cnt + 11'd1;

	if (init) begin
		st         <= S_INIT;
		ready_r    <= 1'b0;
		cnt        <= 16'd0;
		istep      <= 4'd0;
		SDRAM_DQML <= 1'b1;
		SDRAM_DQMH <= 1'b1;
	end else case (st)

	// start-up: 200 us idle, precharge all, two refreshes and the mode
	S_INIT: begin
		cnt <= cnt + 16'd1;
		case (istep)
		4'd0: if (cnt == INIT_CYC[15:0]) begin
				cmd <= CMD_PRE; SDRAM_A[10] <= 1'b1; istep <= 4'd1; cnt <= 16'd0;
			end
		4'd1: if (cnt == 16'd3) begin cmd <= CMD_REF; istep <= 4'd2; cnt <= 16'd0; end
		4'd2: if (cnt == 16'd9) begin cmd <= CMD_REF; istep <= 4'd3; cnt <= 16'd0; end
		4'd3: if (cnt == 16'd9) begin
				cmd <= CMD_LMR; SDRAM_A <= MODE; SDRAM_BA <= 2'b00; istep <= 4'd4; cnt <= 16'd0;
			end
		default: if (cnt == 16'd3) begin
				st <= S_IDLE; ready_r <= 1'b1;
				SDRAM_DQML <= 1'b0; SDRAM_DQMH <= 1'b0;
			end
		endcase
	end

	S_IDLE: begin
		cnt <= 16'd0;
		if (ref_due) begin
			cmd     <= CMD_REF;
			ref_due <= 1'b0;
			st      <= S_WAIT;
			istep   <= 4'd8;              // tRFC
		end
		else if (req_s != req_seen) begin
			req_seen <= req_s;
			m_addr   <= r_addr;
			m_din    <= r_din;
			m_be     <= r_be;
			m_burst  <= r_burst;
			st       <= r_we ? S_WR : S_RD;
		end
	end

	// ACT at 0, READ at 2, 6, 10, 14 (the last one with auto-precharge);
	// the data of the command at cycle c is in dq_in at c + RD_LAT
	S_RD: begin
		cnt <= cnt + 16'd1;
		case (cnt[5:0])
		6'd0: begin cmd <= CMD_ACT; SDRAM_A <= row; SDRAM_BA <= bank; rd_n <= 5'd0; end
		6'd2, 6'd6, 6'd10, 6'd14:
			if (cnt[5:0] == 6'd2 || m_burst) begin
				cmd <= CMD_READ;
				SDRAM_A <= 13'd0;
				// bursts arrive aligned to 32 bytes: col0 is a multiple of 16
				SDRAM_A[8:0] <= col0 | {5'd0, cnt[3:0] - 4'd2};
				SDRAM_A[10] <= (!m_burst || cnt[5:0] == 6'd14);
			end
		default: ;
		endcase

		if (cnt[5:0] >= RD_FIRST && rd_n != (m_burst ? 5'd16 : 5'd4)) begin
			rbuf[rd_n[3:2]][16 * rd_n[1:0] +: 16] <= dq_in;
			rd_n <= rd_n + 5'd1;
			if (rd_n == (m_burst ? 5'd15 : 5'd3)) begin
				done_r <= ~done_r;
				st     <= S_IDLE;
			end
		end
	end

	// ACT at 0, WRITE with auto-precharge at 2 and the four data at 2..5;
	// the write is reported as done when the command is issued (the next ACT
	// waits in S_WAIT for tWR + tRP)
	S_WR: begin
		cnt <= cnt + 16'd1;
		case (cnt[2:0])
		3'd0: begin cmd <= CMD_ACT; SDRAM_A <= row; SDRAM_BA <= bank; end
		3'd2: begin
			cmd <= CMD_WRITE;
			SDRAM_A <= 13'd0; SDRAM_A[8:0] <= col0; SDRAM_A[10] <= 1'b1;
			done_r <= ~done_r;
		end
		default: ;
		endcase
		if (cnt[2:0] >= 3'd2 && cnt[2:0] <= 3'd5) begin
			dq_oe  <= 1'b1;
			dq_out <= m_din[16 * wbeat +: 16];
			{SDRAM_DQMH, SDRAM_DQML} <= ~m_be[2 * wbeat +: 2];
		end
		if (cnt[2:0] == 3'd5) begin
			st    <= S_WAIT;
			istep <= 4'd5;                // tWR 2 + tRP 2 + margin
		end
	end

	S_WAIT: begin
		{SDRAM_DQMH, SDRAM_DQML} <= 2'b00;
		if (istep == 4'd0) st <= S_IDLE;
		else istep <= istep - 4'd1;
	end

	default: st <= S_INIT;
	endcase
end

endmodule

`default_nettype wire
