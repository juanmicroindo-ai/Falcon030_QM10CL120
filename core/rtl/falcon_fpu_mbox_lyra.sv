//============================================================================
// falcon_fpu_mbox_lyra - 68882 FPU mailbox served by the Lyra
//
// Drop-in for falcon_fpu_mbox (same c_*/s_* ports): it sits between
// falcon_system and falcon_sdram. It passes the WHOLE DDRAM bus to the SDRAM
// except the mailbox region (guest $E90000-$E903FF, c_ADDR[24:7]==18'h03A40),
// which it serves from a dual-port RAM:
//   Port A (64 bits) = the core (falcon_fpu_bridge).
//   Port B (16 bits) = the Lyra through the rev21 bus (falcon_fpu_link).
//
// Unlike the original, it has NO FPU (fpu_top), service state machine or
// heartbeat: that role - the one of the ARM program on MiSTer
// (tools/falcon_fpu) - is now played by the Lyra, which keeps MAGIC/VERSION,
// beats HEARTBEAT and computes the operations, writing through the link.
// The mailbox IRQ (set when the request is posted at +$100, cleared when the
// response is written at +$200) goes to the Lyra through ARM_IRQ / pi_irq.
//
// Build WITHOUT FALCON_NO_FPU.
// Byte order: byte k of the 64-bit word (guest 8n+k) in [8k+7:8k].
//
// Falcon030 QM10CL120 v7.F. GPL v2 or later.
//============================================================================
`default_nettype none

module falcon_fpu_mbox_lyra (
	input  wire        clk,
	input  wire        reset,

	// from the core (falcon_system)
	output wire        c_BUSY,
	input  wire  [7:0] c_BURSTCNT,
	input  wire [28:0] c_ADDR,
	output wire [63:0] c_DOUT,
	output wire        c_DOUT_READY,
	input  wire        c_RD,
	input  wire [63:0] c_DIN,
	input  wire  [7:0] c_BE,
	input  wire        c_WE,

	// from the FPU bridge (falcon_fpu_bridge, dma_*)
	input  wire        m_req,
	input  wire        m_we,
	input  wire [23:1] m_addr,
	input  wire  [1:0] m_be,
	input  wire [15:0] m_wdata,
	output wire [15:0] m_rdata,
	output reg         m_ack = 1'b0,

	// to the SDRAM (falcon_sdram)
	input  wire        s_BUSY,
	output wire  [7:0] s_BURSTCNT,
	output wire [28:0] s_ADDR,
	input  wire [63:0] s_DOUT,
	input  wire        s_DOUT_READY,
	output wire        s_RD,
	output wire [63:0] s_DIN,
	output wire  [7:0] s_BE,
	output wire        s_WE,

	// rev21 bus to the Lyra (FPGA side)
	input  wire [15:0] pi_d_i,
	output wire [15:0] pi_d_o,
	output wire        pi_d_oe,
	input  wire        pi_req,
	input  wire        pi_wr,
	output wire        pi_ack,
	output wire        pi_irq,       // = ARM_IRQ: there is an FPU request for the Lyra
	output wire        pi_ready
);

	// The core's memory goes straight through to the SDRAM
	assign s_RD         = c_RD;
	assign s_WE         = c_WE;
	assign s_ADDR       = c_ADDR;
	assign s_DIN        = c_DIN;
	assign s_BE         = c_BE;
	assign s_BURSTCNT   = c_BURSTCNT;
	assign c_BUSY       = s_BUSY;
	assign c_DOUT       = s_DOUT;
	assign c_DOUT_READY = s_DOUT_READY;

	// --- bridge side (port A) ---
	// v0.5: the bridge reaches the mailbox by its own path. It used to go through the SDRAM
	// arbiter, where video comes first: during every line fetch the FPU waited ~5 us.
	// One access = 2 cycles: access and ack (with the data, which the RAM gives registered).
	wire        a_go = m_req & ~m_ack;
	wire  [2:0] a_hi = {m_addr[2:1], 1'b0};      // lane of the high byte (even guest address)
	wire  [7:0] a_be = ({7'd0, m_be[1]} << a_hi) | ({6'd0, m_be[0], 1'b0} << a_hi);
	wire [63:0] a_rdata;
	reg   [2:0] a_hi_q;
	always @(posedge clk) begin
		m_ack  <= a_go;
		a_hi_q <= a_hi;
	end
	assign m_rdata = {a_rdata[8 * a_hi_q +: 8], a_rdata[8 * (a_hi_q | 3'd1) +: 8]};

	// copy of the request header for the link (0xE)
	reg [15:0] h_rseq = 16'd0, h_cmd = 16'd0;
	reg  [2:0] h_kind = 3'd0;
	always @(posedge clk) if (a_go && m_we && m_be == 2'b11) case (m_addr[9:1])
		9'h080: h_rseq <= m_wdata;
		9'h081: h_kind <= m_wdata[2:0];
		9'h082: h_cmd  <= m_wdata;
		default: ;
	endcase

	// --- dual-port mailbox ---
	wire        b_ce, b_we; wire [8:0] b_addr; wire [1:0] b_be;
	wire [15:0] b_wdata, b_rdata; wire b_rvalid, mbox_irq;

	falcon_fpu_mailbox mbox (
		.clk(clk), .reset(reset),
		.a_we(a_go & m_we), .a_re(a_go & ~m_we),
		.a_addr(m_addr[9:3]), .a_be(a_be), .a_wdata({4{m_wdata[7:0], m_wdata[15:8]}}), .a_rdata(a_rdata),
		.b_ce(b_ce), .b_we(b_we), .b_addr(b_addr), .b_be(b_be),
		.b_wdata(b_wdata), .b_rdata(b_rdata), .b_rvalid(b_rvalid),
		.irq(mbox_irq)
	);

	// --- rev21 link to the Lyra ---
	falcon_fpu_link #(.ID(16'h4650), .VERSION(16'h0003)) link (
		.clk(clk), .nReset(~reset),
		.pi_d_i(pi_d_i), .pi_d_o(pi_d_o), .pi_d_oe(pi_d_oe),
		.pi_req(pi_req), .pi_wr(pi_wr), .pi_ack(pi_ack),
		.pi_irq(pi_irq), .pi_ready(pi_ready),
		.b_ce(b_ce), .b_we(b_we), .b_addr(b_addr), .b_be(b_be),
		.b_wdata(b_wdata), .b_rdata(b_rdata), .b_rvalid(b_rvalid),
		.mbox_irq(mbox_irq),
		.h_rseq(h_rseq), .h_kind(h_kind), .h_cmd(h_cmd)
	);

endmodule

`default_nettype wire
