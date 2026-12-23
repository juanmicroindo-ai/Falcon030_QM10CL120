//============================================================================
// falcon_fpu_mailbox - 68882 FPU mailbox, mixed-width dual port
//
// Same role and same map as the memory in falcon_fpu_mbox (Poseidon):
// 1 KiB, guest $E90000-$E903FF. DUAL PORT, in 8 BYTE LANES so that
// Quartus places it in M9K (each lane = one 128x8 TDP RAM):
//   Port A (64 bits): the core's DDRAM side. word a_addr (0..127) = guest
//     bytes 8*a_addr..+7; lane g = a_wdata[8g+:8] = guest byte 8w+g, with
//     byte enables a_be[g] (same convention as falcon_fpu_mbox).
//   Port B (16 bits): the Lyra through the rev21 link. a16 = guest offset/2;
//     row = a16[8:2]; high byte (b_wdata[15:8]) = guest byte 2*a16 in lane
//     (a16[1:0]*2), low byte in the next one -> the Lyra reads 16-bit
//     big-endian guest words, consistent with port A.
//
// IRQ (request for the Lyra): set when the bridge writes the request RSEQ
// (guest +$100 = word A 0x20, byte 0); cleared when the Lyra writes the
// response RSEQ (guest +$200 = word B 0x100). Registered reads
// (1 cycle), like m_ready in the original.
//
// Falcon030 QM10CL120 v7.F. GPL v2 or later.
//============================================================================
`default_nettype none

module falcon_fpu_mailbox (
	input  wire        clk,
	input  wire        reset,

	// Port A: the core's DDRAM side (64 bits)
	input  wire        a_we,
	input  wire        a_re,
	input  wire  [6:0] a_addr,
	input  wire  [7:0] a_be,
	input  wire [63:0] a_wdata,
	output wire [63:0] a_rdata,

	// Port B: Lyra side (16 bits)
	input  wire        b_ce,
	input  wire        b_we,
	input  wire  [8:0] b_addr,
	input  wire  [1:0] b_be,
	input  wire [15:0] b_wdata,
	output wire [15:0] b_rdata,
	output reg         b_rvalid,

	output reg         irq
);
	localparam [6:0] WORD_REQ_RSEQ = 7'h20;   // guest +$100 / 8
	localparam [8:0] W16_RPL_RSEQ  = 9'h100;   // guest +$200 / 2

	wire [6:0] b_row    = b_addr[8:2];          // 64-bit row addressed
	wire [2:0] b_lane_hi = {b_addr[1:0], 1'b0}; // lane of the high byte (guest 2*a16)
	wire [2:0] b_lane_lo = b_lane_hi + 3'd1;

	// port B write mask: one bit per lane (the high and the low one)
	wire [7:0] b_wen = (b_ce && b_we)
	                 ? ( (b_be[1] ? (8'd1 << b_lane_hi) : 8'd0)
	                   | (b_be[0] ? (8'd1 << b_lane_lo) : 8'd0) )
	                 : 8'd0;

	wire [63:0] qa_all, qb_all;

	// 8 byte lanes, each a TRUE dual-port 128x8 M9K.
	// altsyncram is INSTANTIATED (BIDIR_DUAL_PORT) to guarantee M9K:
	// template inference does not map this dual port well and it ended up in
	// logic (~20k ALUTs). The behavioural model is for simulation only.
	genvar g;
	generate for (g = 0; g < 8; g = g + 1) begin : lane
		wire [7:0] qa_g, qb_g;
		wire       we_a = a_we && a_be[g];
		wire       we_b = b_wen[g];
		wire [7:0] da   = a_wdata[8*g +: 8];
		// port B data for this lane: high byte if it is the high lane
		wire [7:0] db   = (b_lane_hi == g[2:0]) ? b_wdata[15:8] : b_wdata[7:0];

		// synthesis translate_off
		(* ramstyle = "M9K" *) reg [7:0] m [0:127];
		reg [7:0] qa_s, qb_s;
		integer i;
		initial begin for (i = 0; i < 128; i = i + 1) m[i] = 8'd0; qa_s = 0; qb_s = 0; end
		always @(posedge clk) begin
			if (we_a) m[a_addr] <= da;   qa_s <= m[a_addr];
			if (we_b) m[b_row]  <= db;   qb_s <= m[b_row];
		end
		assign qa_g = qa_s;
		assign qb_g = qb_s;
		// synthesis translate_on

		// synthesis read_comments_as_HDL on
		//	altsyncram #(
		//		.operation_mode("BIDIR_DUAL_PORT"),
		//		.width_a(8),  .widthad_a(7), .numwords_a(128),
		//		.width_b(8),  .widthad_b(7), .numwords_b(128),
		//		.ram_block_type("M9K"), .lpm_type("altsyncram"),
		//		.outdata_reg_a("UNREGISTERED"), .outdata_reg_b("UNREGISTERED"),
		//		.address_reg_b("CLOCK0"), .indata_reg_b("CLOCK0"), .wrcontrol_wraddress_reg_b("CLOCK0"),
		//		.rdcontrol_reg_b("CLOCK0"), .byteena_reg_b("CLOCK0"),
		//		.read_during_write_mode_port_a("OLD_DATA"),
		//		.read_during_write_mode_port_b("OLD_DATA"),
		//		.read_during_write_mode_mixed_ports("OLD_DATA"),
		//		.power_up_uninitialized("FALSE")
		//	) ram (
		//		.clock0(clk),
		//		.address_a(a_addr), .data_a(da), .wren_a(we_a), .q_a(qa_g),
		//		.address_b(b_row),  .data_b(db), .wren_b(we_b), .q_b(qb_g)
		//	);
		// synthesis read_comments_as_HDL off

		assign qa_all[8*g +: 8] = qa_g;
		assign qb_all[8*g +: 8] = qb_g;
	end endgenerate

	assign a_rdata = qa_all;                    // registered inside each lane

	// Port B: mux of the 2 lanes addressed, with the select from the access
	// cycle (qb is already registered) -> 1 cycle of latency
	reg [2:0] bhi_d, blo_d;
	always @(posedge clk) begin
		bhi_d    <= b_lane_hi;
		blo_d    <= b_lane_lo;
		b_rvalid <= b_ce & ~b_we;
	end
	assign b_rdata = {qb_all[8*bhi_d +: 8], qb_all[8*blo_d +: 8]};

	// IRQ
	wire a_post = a_we && (a_addr == WORD_REQ_RSEQ) && a_be[0];
	wire b_done = b_ce && b_we && (b_addr == W16_RPL_RSEQ);
	always @(posedge clk) begin
		if (reset)       irq <= 1'b0;
		else if (a_post) irq <= 1'b1;
		else if (b_done) irq <= 1'b0;
	end

endmodule

`default_nettype wire
