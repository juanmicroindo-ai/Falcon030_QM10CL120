module tb_midi_top(input clk, input reset, input [1:0] sel, input wr_cr, input wr_tdr, input rd_sr, input rd_rdr, input [7:0] din,
 output [7:0] sr, output [7:0] rdr, input pin_rx, output pin_tx, output pin_oe,
 input bck, input lrck, input sd, input signed [15:0] in_l, input signed [15:0] in_r, output signed [15:0] out_l, output signed [15:0] out_r,
 input sck, input ss, input mosi, output miso);
 reg [31:0] acc=0; reg en=0;
 always @(posedge clk) if (acc+500000>=32000000) begin acc<=acc+500000-32000000; en<=1; end else begin acc<=acc+500000; en<=0; end
 wire txd,rxd; wire [7:0] d; wire s; reg [1:0] rs=3; always @(posedge clk) rs<={rs[0],rxd};
 falcon_acia_6850 a(.clk,.clk_en(en),.rd_sr,.rd_rdr,.wr_cr,.wr_tdr,.din,.sr,.rdr,.irq(),.txd,.rxd(rs[1]));
 falcon_midi m(.clk,.reset,.sel,.acia_tx(txd),.acia_rx(rxd),.pin_rx,.pin_tx,.pin_tx_oe(pin_oe),.ser_data(d),.ser_strobe(s),
  .i2s_bck(bck),.i2s_lrck(lrck),.i2s_sd(sd),.in_l,.in_r,.out_l,.out_r);
 user_io #(.STRLEN(8),.SERIAL_CHANNEL(3'd1)) u(.conf_str("FALCON;;"),.clk_sys(clk),.clk_sd(clk),.SPI_CLK(sck),.SPI_SS_IO(ss),.SPI_MISO(miso),.SPI_MOSI(mosi),
  .serial_data(d),.serial_strobe(s));
endmodule
