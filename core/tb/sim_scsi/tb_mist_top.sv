module tb_mist_top (
	input             clk,
	input             reset,
	input             bus_cs, input bus_stb, input bus_we, input [3:1] bus_addr,
	input             bus_uds, input bus_lds, input [15:0] bus_din,
	output     [15:0] bus_dout, output bus_ack, output bus_berr, output irq,
	output            dma_req, output dma_we, output [23:1] dma_addr, output [1:0] dma_be,
	output     [15:0] dma_wdata, input [15:0] dma_rdata, input dma_ack,
	// MiST user_io side
	output     [31:0] m_lba, output [3:0] m_rd, output [3:0] m_wr, input m_ack,
	input       [8:0] m_buff_addr, input [7:0] m_dout, input m_dout_strobe, output [7:0] m_din,
	input       [3:0] m_img_mounted, input [63:0] m_img_size,
	output            scsi_led
);
wire  [6:0] c_img_mounted; wire [63:0] c_img_size;
wire [31:0] c_lba [7]; wire [6:0] c_rd, c_wr, c_ack; wire [5:0] c_blk_cnt [7];
wire [13:0] c_buff_addr; wire [7:0] c_buff_dout; wire c_buff_wr; wire [7:0] c_buff_din [7];
wire  [2:0] img_mounted = c_img_mounted[6:4];
wire        img_readonly = 1'b0;
wire [63:0] img_size = c_img_size;
wire [31:0] sd_lba0, sd_lba1, sd_lba2; wire [2:0] sd_rd, sd_wr; wire [2:0] sd_ack = c_ack[6:4];
wire  [5:0] sd_blk_cnt; wire [13:0] sd_buff_addr = c_buff_addr; wire [7:0] sd_buff_dout = c_buff_dout;
wire  [7:0] sd_buff_din0, sd_buff_din1, sd_buff_din2; wire sd_buff_wr = c_buff_wr;
assign c_lba[0]=0; assign c_lba[1]=0; assign c_lba[2]=0; assign c_lba[3]=0;
assign c_lba[4]=sd_lba0; assign c_lba[5]=sd_lba1; assign c_lba[6]=sd_lba2;
assign c_rd = {sd_rd, 4'b0}; assign c_wr = {sd_wr, 4'b0};
genvar gi; generate for (gi=0; gi<7; gi=gi+1) begin : g
 assign c_blk_cnt[gi] = sd_blk_cnt; end endgenerate
assign c_buff_din[0]=0; assign c_buff_din[1]=0; assign c_buff_din[2]=0; assign c_buff_din[3]=0;
assign c_buff_din[4]=sd_buff_din0; assign c_buff_din[5]=sd_buff_din1; assign c_buff_din[6]=sd_buff_din2;
falcon_sd_bridge br (.clk(clk), .reset(reset),
 .c_lba(c_lba), .c_rd(c_rd), .c_wr(c_wr), .c_blk_cnt(c_blk_cnt), .c_ack(c_ack),
 .c_buff_addr(c_buff_addr), .c_buff_dout(c_buff_dout), .c_buff_wr(c_buff_wr), .c_buff_din(c_buff_din),
 .c_img_mounted(c_img_mounted), .c_img_size(c_img_size),
 .m_lba(m_lba), .m_rd(m_rd), .m_wr(m_wr), .m_ack(m_ack), .m_buff_addr(m_buff_addr), .m_dout(m_dout),
 .m_dout_strobe(m_dout_strobe), .m_din(m_din), .m_img_mounted(m_img_mounted), .m_img_size(m_img_size));
wire        hdc_acc, hdc_we;
wire  [2:0] hdc_rs;
wire  [7:0] hdc_wdata, hdc_rdata;
wire        hdc_irq_set, hdc_irq_clr;
wire        hdc_push_req, hdc_push_ack, hdc_pull_req, hdc_pull_ack, hdc_flush;
wire  [7:0] hdc_push_byte, hdc_pull_byte;

wire [31:0] f_lba0, f_lba1;
wire  [1:0] f_rd, f_wr;
wire  [7:0] f_din0, f_din1;
wire        f_led;

falcon_fdc #(.CLK_HZ(32000000), .EXT_SCSI(1)) fdc (
	.clk(clk), .reset(reset),
	.bus_cs(bus_cs), .bus_stb(bus_stb), .bus_we(bus_we), .bus_addr(bus_addr),
	.bus_uds(bus_uds), .bus_lds(bus_lds), .bus_din(bus_din), .bus_dout(bus_dout),
	.bus_ack(bus_ack), .bus_berr(bus_berr),
	.irq(irq),
	.dma_req(dma_req), .dma_we(dma_we), .dma_addr(dma_addr), .dma_be(dma_be),
	.dma_wdata(dma_wdata), .dma_rdata(dma_rdata), .dma_ack(dma_ack),
	.drv_sel(2'b11), .side_sel(1'b1),
	.img_mounted(2'b00), .img_readonly(1'b0), .img_size(64'd0),
	.sd_lba0(f_lba0), .sd_lba1(f_lba1), .sd_rd(f_rd), .sd_wr(f_wr), .sd_ack(2'b00),
	.sd_buff_addr(9'd0), .sd_buff_dout(8'd0), .sd_buff_din0(f_din0), .sd_buff_din1(f_din1),
	.sd_buff_wr(1'b0),
	.led(f_led),
	.hdc_acc(hdc_acc), .hdc_we(hdc_we), .hdc_rs(hdc_rs), .hdc_wdata(hdc_wdata),
	.hdc_rdata(hdc_rdata), .hdc_irq_set(hdc_irq_set), .hdc_irq_clr(hdc_irq_clr),
	.hdc_push_req(hdc_push_req), .hdc_push_byte(hdc_push_byte), .hdc_push_ack(hdc_push_ack),
	.hdc_pull_req(hdc_pull_req), .hdc_pull_byte(hdc_pull_byte), .hdc_pull_ack(hdc_pull_ack),
	.hdc_flush(hdc_flush)
);

falcon_scsi #(.CLK_HZ(32000000)) scsi (
	.clk(clk), .reset(reset),
	.acc(hdc_acc), .we(hdc_we), .rs(hdc_rs), .wdata(hdc_wdata), .rdata(hdc_rdata),
	.irq_set(hdc_irq_set), .irq_clr(hdc_irq_clr),
	.dma_push_req(hdc_push_req), .dma_push_byte(hdc_push_byte), .dma_push_ack(hdc_push_ack),
	.dma_pull_req(hdc_pull_req), .dma_pull_byte(hdc_pull_byte), .dma_pull_ack(hdc_pull_ack),
	.dma_flush(hdc_flush),
	.img_mounted(img_mounted), .img_readonly(img_readonly), .img_size(img_size),
	.sd_lba0(sd_lba0), .sd_lba1(sd_lba1), .sd_lba2(sd_lba2),
	.sd_rd(sd_rd), .sd_wr(sd_wr), .sd_ack(sd_ack), .sd_blk_cnt(sd_blk_cnt),
	.sd_buff_addr(sd_buff_addr), .sd_buff_dout(sd_buff_dout),
	.sd_buff_din0(sd_buff_din0), .sd_buff_din1(sd_buff_din1), .sd_buff_din2(sd_buff_din2),
	.sd_buff_wr(sd_buff_wr),
	.led(scsi_led)
);

endmodule
