// Falcon MIDI on the v7.F
//   sel 0 Internal: RP2040 synthesizer (bytes through user_io, serial channel 1; back over I2S)
//       1 Jacks:    U13/U11 on the ARM board (J19 OUT, J20 IN)
//       2 Both
//       3 Loop:     OUT -> IN inside the FPGA, no synthesizer
module falcon_midi #(
	parameter int BIT_CLKS = 1024           // clk per bit at 31250 baud (ACIA: 500 kHz / 16)
) (
	input  wire        clk,
	input  wire        reset,
	input  wire  [1:0] sel,

	input  wire        acia_tx,
	output wire        acia_rx,

	input  wire        pin_rx,
	output reg         pin_tx = 1'b1,
	output reg         pin_tx_oe = 1'b0,

	output reg   [7:0] ser_data = 8'd0,
	output reg         ser_strobe = 1'b0,

	input  wire        i2s_bck,
	input  wire        i2s_lrck,
	input  wire        i2s_sd,

	input  wire signed [15:0] in_l, in_r,
	output reg  signed [15:0] out_l = 16'sd0, out_r = 16'sd0
);

wire synth = (sel == 2'd0) || (sel == 2'd2);
wire jacks = (sel == 2'd1) || (sel == 2'd2);

always @(posedge clk) begin
	pin_tx    <= jacks ? acia_tx : 1'b1;
	pin_tx_oe <= jacks;
end
assign acia_rx = (sel == 2'd3) ? acia_tx : jacks ? pin_rx : 1'b1;

// ---------------- byte sent by the ACIA (8N1, 31250) ----------------
reg [10:0] bcnt = 11'd0;
reg  [3:0] bitn = 4'd0;
reg        rxing = 1'b0, armed = 1'b0;
reg  [7:0] sr = 8'd0;
reg  [5:0] hold = 6'd0;
always @(posedge clk) begin
	if (hold != 0) hold <= hold - 1'd1;
	ser_strobe <= (hold != 0) && (hold < 6'd48);      // the data is stable before and after the pulse
	if (reset || !synth) begin
		rxing <= 1'b0; armed <= 1'b0;
	end else if (!rxing) begin
		if (acia_tx) armed <= 1'b1;
		else if (armed) begin rxing <= 1'b1; bcnt <= 11'(BIT_CLKS/2); bitn <= 4'd0; end
	end else if (bcnt != 0) bcnt <= bcnt - 1'd1;
	else begin
		bcnt <= 11'(BIT_CLKS - 1);
		bitn <= bitn + 1'd1;
		if (bitn == 0) begin if (acia_tx) rxing <= 1'b0; end
		else if (bitn <= 8) sr <= {acia_tx, sr[7:1]};
		else begin
			rxing <= 1'b0;
			armed <= acia_tx;
			if (acia_tx) begin ser_data <= sr; hold <= 6'd63; end
		end
	end
end

// ---------------- I2S from the RP2040: 24 kHz, 16 bits, BCK 768 kHz ----------------
reg  [2:0] bck_s = 3'd0;
reg  [1:0] lr_s = 2'd0, sd_s = 2'd0;
always @(posedge clk) begin
	bck_s <= {bck_s[1:0], i2s_bck};
	lr_s  <= {lr_s[0], i2s_lrck};
	sd_s  <= {sd_s[0], i2s_sd};
end
wire bck_up = bck_s[1] & ~bck_s[2];

reg [15:0] sh = 16'd0;
reg        lr_d = 1'b0;
reg  [4:0] nb = 5'd0;                // bits since the last LRCK change
reg  [5:0] good = 6'd0;              // consecutive half frames of exactly 16 bits
reg [11:0] idle = 12'd0;
reg signed [15:0] hl = 16'sd0, cl = 16'sd0, cr = 16'sd0, pl = 16'sd0, pr = 16'sd0;
reg  [9:0] mid = 10'd0;
wire       lock = &good;
wire [15:0] word = {sh[14:0], sd_s[1]};
always @(posedge clk) begin
	if (mid != 0) mid <= mid - 1'd1;
	if (bck_up) begin
		sh   <= word;
		lr_d <= lr_s[1];
		if (lr_s[1] != lr_d) begin          // this bit is the last one of the previous channel
			nb <= 5'd0;
			if (nb == 5'd15) begin if (!lock) good <= good + 1'd1; end
			else good <= 6'd0;
			if (!lr_d) hl <= word;
			else begin pl <= cl; pr <= cr; cl <= hl; cr <= word; mid <= 10'd667; end
		end else if (nb != 5'd31) nb <= nb + 1'd1;
		idle <= 12'd0;
	end else if (idle != 12'hfff) idle <= idle + 1'd1;
	else good <= 6'd0;                      // no clock: silence
	if (!lock) begin cl <= 16'sd0; cr <= 16'sd0; pl <= 16'sd0; pr <= 16'sd0; end
end

// x2 linear interpolation (48 kHz) and saturating mix
function automatic signed [15:0] sat(input signed [17:0] v);
	sat = (v > 18'sd32767) ? 16'sd32767 : (v < -18'sd32768) ? -16'sd32768 : v[15:0];
endfunction
wire signed [16:0] suml = pl + cl, sumr = pr + cr;
reg  signed [15:0] ml = 16'sd0, mr = 16'sd0;
always @(posedge clk) begin
	ml    <= (mid != 0) ? suml[16:1] : cl;
	mr    <= (mid != 0) ? sumr[16:1] : cr;
	out_l <= sat(18'(in_l) + (synth ? 18'(ml) : 18'sd0));
	out_r <= sat(18'(in_r) + (synth ? 18'(mr) : 18'sd0));
end
endmodule
