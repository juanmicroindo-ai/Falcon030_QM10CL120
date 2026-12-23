`timescale 1ns/1ps
module tb_top;
reg clk50 = 0; always #10 clk50 = ~clk50;
wire [7:0] r,g,b; wire hs,vs,led,al,ar,bck,lrck,dat;
wire [12:0] sa; wire [15:0] sdq; wire dqml,dqmh,nwe,ncas,nras,ncs,cke,sclk; wire [1:0] ba;
wire spi_do;
falcon_qm10cl120_top dut(.CLOCK_50(clk50),.LED(led),.VGA_R(r),.VGA_G(g),.VGA_B(b),.VGA_HS(hs),.VGA_VS(vs),
 .SPI_SCK(1'b0),.SPI_DO(spi_do),.SPI_DI(1'b0),.SPI_SS2(1'b1),.SPI_SS3(1'b1),.CONF_DATA0(1'b1),
 .I2S_BCK(bck),.I2S_LRCK(lrck),.I2S_DATA(dat),.AUDIO_L(al),.AUDIO_R(ar),
 .SDRAM_A(sa),.SDRAM_DQ(sdq),.SDRAM_DQML(dqml),.SDRAM_DQMH(dqmh),.SDRAM_nWE(nwe),.SDRAM_nCAS(ncas),.SDRAM_nRAS(nras),.SDRAM_nCS(ncs),.SDRAM_BA(ba),.SDRAM_CLK(sclk),.SDRAM_CKE(cke));
integer hs_e=0, vs_e=0, al_e=0, cmds=0, refs=0, mrs=0; reg hs_d=1, vs_d=1, al_d=0;
always @(posedge clk50) begin
  hs_d<=hs; vs_d<=vs; al_d<=al;
  if (hs_d & ~hs) hs_e<=hs_e+1;
  if (vs_d & ~vs) vs_e<=vs_e+1;
  if (al_d != al) al_e<=al_e+1;
end
always @(posedge sclk) if (!ncs) begin cmds<=cmds+1; if (!nras && !ncas && nwe) refs<=refs+1; if (!nras && !ncas && !nwe) mrs<=mrs+1; end
integer fbv_e=0, dvs_e=0; reg fbv_d=1, dvs_d=1;
always @(posedge clk50) begin fbv_d<=dut.v_vs; dvs_d<=dut.d_vs; if (fbv_d & ~dut.v_vs) fbv_e<=fbv_e+1; if (dvs_d & ~dut.d_vs) dvs_e<=dvs_e+1; end
initial begin force dut.ypbpr = 1'b0; force dut.no_csync = 1'b0; end
initial begin
  #(12_000_000);
  $display("v_vs edges=%0d d_vs edges=%0d ypbpr=%b no_csync=%b sd_off=%b audio_l=%h al=%b fb_v=%0d use25=%b", fbv_e, dvs_e, dut.ypbpr, dut.no_csync, dut.sd_off, dut.audio_l, al, dut.fb_v, dut.use25);
  $display("HS edges=%0d VS edges=%0d AUDIO_L changes=%0d SDRAM commands=%0d refreshes=%0d MRS=%0d LED=%b CKE=%b", hs_e, vs_e, al_e, cmds, refs, mrs, led, cke);
  $finish;
end
endmodule
