//============================================================================
// Falcon030 for Poseidon - real pixel clock for the VGA modes
//
// In the VGA monitor modes the Videl counts dots at 25.175 MHz with a
// fractional accumulator on the 32 MHz system clock: each dot lasts 1 or 2
// cycles (31 or 62 ns) instead of 39.7 ns. MiSTer does not notice because its
// scaler resamples the picture; here it would go out as it is to the VGA and
// the monitor (or the OSSC) would see columns of different widths.
//
// All Videl outputs (colour, syncs, blanking) change only with ce_pix, so
// they are written to a FIFO with ce_pix and read with a real pixel clock:
// clk_pix = clk_sys x 33/42 on the v7.F (25.170 MHz, output c3 of the same
// PLL; 48/61 on the Poseidon), the same ratio as the Videl accumulator,
// which common/build_id.tcl patches. The FIFO does not drift: every line
// comes out with the same length, with no dots skipped or repeated (as in the FP-1100 and the
// NewBrain, with exact-ratio clocks). The read pointer is only re-centred at
// start-up or on a mode change, when the fill level goes out of
// range.
//
// Mode class, measured on every line (32 MHz cycles per pixel):
//   1.00 / 2.00 / 4.00 -> 32 MHz base (RGB, TV, mono): direct path
//   1.27 / 2.54 / 5.08 -> 25.175 MHz base (VGA): this FIFO, reading one
//                         pixel every 1, 2 or 4 clk_pix cycles
// use25 changes when 8 lines in a row give the same class.
//============================================================================
`default_nettype none

module falcon_vga_resync #(
	// Maximum visible width (0 = no limit). The TT030 gives the ST modes (low and
	// medium) with the border inside the visible window: 672 dots, and a
	// monitor expecting 640x480 samples them badly (columns, mixed colours).
	// With MAXW = 640 and crop at 1 the extra dots are blanked equally on
	// both sides.
	parameter integer MAXW = 0
) (
	input  wire       clk,          // 32 MHz
	input  wire       reset,
	input  wire       ce_pix,
	input  wire [5:0] r_in, g_in, b_in,
	input  wire       hs_in, vs_in, hb_in, vb_in,
	input  wire       crop,         // (any clock, static) crop to MAXW
	output reg        use25 = 1'b0, // (clk) the picture must go out through clk_pix

	input  wire       clk_pix,      // 33/42 of clk on the v7.F
	output reg  [5:0] r, g, b,
	output reg        hs, vs, hb, vb
);

//---------------------------------------------------------------------------
// Classification (clk)
//---------------------------------------------------------------------------
reg        hb_d;
reg [11:0] cyc = 12'd0;
reg [10:0] pix = 11'd0;
reg  [2:0] cls_last = 3'd0;
reg  [2:0] cls_run  = 3'd0;
reg  [1:0] div_w = 2'd0;          // log2 of dots per pixel in the 25 base

wire [19:0] c100 = cyc * 7'd100;
function automatic [2:0] classify(input [19:0] c, input [10:0] p);
	// 0: 32/1  1: 25/1  2: 32/2  3: 25/2  4: 32/4  5: 25/4  6: other
	if      (c < p * 10'd113) classify = 3'd0;
	else if (c < p * 10'd160) classify = 3'd1;
	else if (c < p * 10'd227) classify = 3'd2;
	else if (c < p * 10'd320) classify = 3'd3;
	else if (c < p * 10'd450) classify = 3'd4;
	else if (c < p * 10'd600) classify = 3'd5;
	else                      classify = 3'd6;
endfunction
wire [2:0] cls_now = classify(c100, pix);

always @(posedge clk) begin
	if (ce_pix) hb_d <= hb_in;
	if (~&cyc) cyc <= cyc + 12'd1;
	if (ce_pix && ~&pix) pix <= pix + 11'd1;

	// one whole line: from rise to rise of the horizontal blanking
	if (ce_pix && hb_in && !hb_d) begin
		cyc <= 12'd1;
		pix <= 11'd1;
		cls_last <= cls_now;
		if (cls_now != cls_last) cls_run <= 3'd0;
		else if (cls_run != 3'd7) cls_run <= cls_run + 3'd1;
		if (cls_run == 3'd6 && cls_now == cls_last) begin
			use25 <= cls_now[0] && cls_now != 3'd6 && cls_now != 3'd7;
			div_w <= cls_now[2:1];
		end
	end

	if (reset) use25 <= 1'b0;
end

//---------------------------------------------------------------------------
// FIFO of 256 samples {hb, vb, hs, vs, r, g, b}
//---------------------------------------------------------------------------
reg [21:0] mem [0:255];
reg  [7:0] wptr = 8'd0;
reg  [7:0] wgray = 8'd0;

always @(posedge clk) if (ce_pix) begin
	mem[wptr] <= {hb_in, vb_in, hs_in, vs_in, r_in, g_in, b_in};
	wptr  <= wptr + 8'd1;
	wgray <= (wptr + 8'd1) ^ ((wptr + 8'd1) >> 1);
end

//---------------------------------------------------------------------------
// Read side (clk_pix)
//---------------------------------------------------------------------------
reg  [7:0] wg1, wg2;
reg  [1:0] div1, div2;
reg        crop1, crop2;
always @(posedge clk_pix) begin
	crop1 <= crop; crop2 <= crop1;
	wg1 <= wgray; wg2 <= wg1;
	div1 <= div_w; div2 <= div1;
end

function automatic [7:0] gray2bin(input [7:0] g);
	integer i;
	begin
		gray2bin[7] = g[7];
		for (i = 6; i >= 0; i = i - 1) gray2bin[i] = gray2bin[i+1] ^ g[i];
	end
endfunction

localparam [7:0] TARGET = 8'd96;

reg  [7:0] rptr = 8'd0;
reg [10:0] vis_n = 11'd0, vis_w = 11'd0;   // MAXW: visible dots (this line / the previous one)
reg        hb_r = 1'b1;
wire [10:0] cut = (vis_w - MAXW[10:0]) >> 1;
reg  [1:0] rdiv = 2'd0;
reg [21:0] q;
wire [7:0] wbin = gray2bin(wg2);
wire [7:0] occ  = wbin - rptr;

wire       rd_ce = (rdiv == ((2'd1 << div2) - 2'd1)) || (div2 == 2'd0);

always @(posedge clk_pix) begin
	rdiv <= rd_ce ? 2'd0 : rdiv + 2'd1;
	q <= mem[rptr];

	if (rd_ce) begin
		{hb, vb, hs, vs, r, g, b} <= q;
		if (MAXW != 0) begin
			// width of the previous line and position in this one
			if (!q[21]) vis_n <= vis_n + (11'd1 << div2);   // in clk_pix dots
			if (q[21] && !hb_r) begin vis_w <= vis_n; vis_n <= 11'd0; end
			hb_r <= q[21];
			if (crop2 && !q[21] && vis_w > MAXW[10:0] &&
			    (vis_n < cut || vis_n >= vis_w - cut)) begin
				hb <= 1'b1; r <= 6'd0; g <= 6'd0; b <= 6'd0;
			end
		end
		if (occ < 8'd16 || occ > 8'd240)
			rptr <= wbin - TARGET;                    // start-up or mode change
		else
			rptr <= rptr + 8'd1;
	end
end

endmodule

`default_nettype wire
