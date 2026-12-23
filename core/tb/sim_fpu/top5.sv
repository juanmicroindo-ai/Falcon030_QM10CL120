module top(input clk, input mbrst, input reset, input cold, input por, input turbo,
 input DDRAM_BUSY, output [7:0] DDRAM_BURSTCNT, output [28:0] DDRAM_ADDR, input [63:0] DDRAM_DOUT, input DDRAM_DOUT_READY,
 output DDRAM_RD, output [63:0] DDRAM_DIN, output [7:0] DDRAM_BE, output DDRAM_WE,
 input [15:0] pi_d_i, output [15:0] pi_d_o, output pi_d_oe, input pi_req, input pi_wr, output pi_ack, output pi_irq, output pi_ready,
 output o_cpreq, output o_cpwe, output [4:0] o_cpoff, output [31:0] o_cprd, output o_cpack, output [4:0] o_st, output o_d3, output o_d3ack, output o_busy, output [5:0] o_gap, output [3:0] o_dst, output o_ce, output [15:0] o_resp, output o_vid, output [2:0] o_owner, output [1:0] o_ast);
 wire b; wire [7:0] bc; wire [28:0] ad; wire [63:0] dout64; wire dr, rd, we; wire [63:0] di; wire [7:0] be;
 wire [31:0] l[7]; wire [5:0] bk[7]; wire [7:0] sdi[7];
 wire mb_req,mb_we,mb_ack; wire [23:1] mb_addr; wire [1:0] mb_be; wire [15:0] mb_wdata,mb_rdata;
 falcon_system #(.CLK_HZ(32000000)) system(.clk(clk),.reset(reset),.cold_reset(cold),.por(por),.ram_mb(4'd14),.ram_tos(1'b0),.monitor(2'b10),.cpu_turbo(turbo),.tstat_en(1'b0),
  .ld_wr(1'b0),.ld_addr(24'd0),.ld_data(8'd0),.ld_busy(),.ps2_key(11'd0),.ps2_mouse(25'd0),.joy0(0),.joy1(0),.ana0(0),.ana1(0),.rtc(65'd0),
  .nv_init(1'b0),.nv_addr(6'd0),.nv_din(8'd0),.nv_wr(1'b0),.nv_dout(),.nv_changed(),.nv_ready(),
  .img_mounted(7'd0),.img_readonly(1'b0),.img_size(64'd0),.sd_lba(l),.sd_rd(),.sd_wr(),.sd_blk_cnt(bk),.sd_ack(7'd0),.sd_buff_addr(14'd0),.sd_buff_dout(8'd0),.sd_buff_din(sdi),.sd_buff_wr(1'b0),
  .r(),.g(),.b(),.hsync(),.vsync(),.hblank(),.vblank(),.ce_pix(),.audio_l(),.audio_r(),.midi_rx(1'b1),.midi_tx(),.ser_rx(1'b1),.ser_tx(),.fdd_led(),.hdd_led(),
  .mb_req,.mb_we,.mb_addr,.mb_be,.mb_wdata,.mb_rdata,.mb_ack,.DDRAM_BUSY(b),.DDRAM_BURSTCNT(bc),.DDRAM_ADDR(ad),.DDRAM_DOUT(dout64),.DDRAM_DOUT_READY(dr),.DDRAM_RD(rd),.DDRAM_DIN(di),.DDRAM_BE(be),.DDRAM_WE(we));
 falcon_fpu_mbox_lyra mb(.m_req(mb_req),.m_we(mb_we),.m_addr(mb_addr),.m_be(mb_be),.m_wdata(mb_wdata),.m_rdata(mb_rdata),.m_ack(mb_ack),.clk(clk),.reset(mbrst),.c_BUSY(b),.c_BURSTCNT(bc),.c_ADDR(ad),.c_DOUT(dout64),.c_DOUT_READY(dr),.c_RD(rd),.c_DIN(di),.c_BE(be),.c_WE(we),
  .s_BUSY(DDRAM_BUSY),.s_BURSTCNT(DDRAM_BURSTCNT),.s_ADDR(DDRAM_ADDR),.s_DOUT(DDRAM_DOUT),.s_DOUT_READY(DDRAM_DOUT_READY),.s_RD(DDRAM_RD),.s_DIN(DDRAM_DIN),.s_BE(DDRAM_BE),.s_WE(DDRAM_WE),.*);
 assign o_cpreq=system.cp_req, o_cpwe=system.cp_we, o_cpoff=system.cp_off, o_cprd=system.cp_rdata, o_cpack=system.cp_ack;
 assign o_st=5'(system.fpu.st), o_d3=system.d3_req, o_d3ack=system.d3_ack, o_busy=system.fpu.busy, o_gap=system.fpu.gap, o_dst=system.fpu.dst, o_ce=system.cpu_ce, o_resp=system.fpu.resp, o_vid=system.memarb.vid_req, o_owner=system.memarb.owner, o_ast=system.memarb.st;
endmodule
