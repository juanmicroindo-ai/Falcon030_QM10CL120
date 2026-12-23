//============================================================================
// Atari Falcon030 for QMTech 10CL120 + mist-juanmicrov120 v7.F
// (Calypso RP2040 over SPI, RGB888 VGA, hybrid PWM/sigma-delta audio and I2S)
//
// Based on Shaeon's Poseidon port (Falcon_Poseidon), which is apolkosnik's
// MiSTer Falcon030 (branch ap030). Changes for the v7.F: board pins and
// clock, Cyclone 10 LP PLL, 8-bit VGA, sigma-delta analogue output, 68882
// FPU computed by a Luckfox Lyra over the ARM bus (rev21) instead of the
// FPGA, MIDI and NVRAM. The ARM bus stays in high impedance unless the
// Lyra reads.
//
// Original text of the Poseidon port:
//
// Wrapper of falcon_system (apolkosnik's Falcon_MiSTer, branch ap030) with
// the MiST modules: user_io, data_io and mist_video. It replaces Falcon.sv
// and MiSTer's sys/ framework.
//
//   - Memory: MiSTer's DDR3 becomes the SDRAM (falcon_sdram).
//   - Disks: 4 images (Floppy A, Floppy B or CD-ROM, IDE master, SCSI 0)
//     through falcon_sd_bridge.
//   - 68882 FPU in the FPGA (rtl/fpu): falcon_fpu_mbox serves the mailbox of
//     the core's bridge, which an ARM program serves on MiSTer.
//     (Not on the v7.F: the Lyra serves it, see above.)
//   - NVRAM kept in FALCON.RAM (stock MiST firmware, v0.3).
//
// Port by Shaeon (Carlos Palmero).
//============================================================================

module falcon_qm10cl120_top
(
	input         CLOCK_50,

	output        LED,

	output  [7:0] VGA_R,
	output  [7:0] VGA_G,
	output  [7:0] VGA_B,
	output        VGA_HS,
	output        VGA_VS,

	input         SPI_SCK,
	inout         SPI_DO,
	input         SPI_DI,
	input         SPI_SS2,
	input         SPI_SS3,
	input         CONF_DATA0,

	output        I2S_BCK,
	output        I2S_LRCK,
	output        I2S_DATA,

	output        AUDIO_L,
	output        AUDIO_R,

	// MIDI: jacks on the ARM board (U13/U11) and I2S from the RP2040 synthesizer (H1)
	output        MIDI_TX,
	input         MIDI_RX,
	input         SYN_BCK,
	input         SYN_LRCK,
	input         SYN_DATA,

	output [12:0] SDRAM_A,
	inout  [15:0] SDRAM_DQ,
	output        SDRAM_DQML,
	output        SDRAM_DQMH,
	output        SDRAM_nWE,
	output        SDRAM_nCAS,
	output        SDRAM_nRAS,
	output        SDRAM_nCS,
	output  [1:0] SDRAM_BA,
	output        SDRAM_CLK,
	output        SDRAM_CKE,

	// ARM bus rev21 to the Lyra (U1; shares pins with connector U9).
	// pi68k_kernel protocol (the same as Minimig-Lyra v2.0).
	input         ARM_REQ,
	input         ARM_WR,
	inout  [15:0] ARM_D,
	output        ARM_ACK,
	output        ARM_IRQ,
	output        ARM_READY
);

`include "build_id.v"

`ifdef BIG_OSD
localparam bit BIG_OSD = 1;
`else
localparam bit BIG_OSD = 0;
`endif

// data_io indexes: 0 = FALCON.ROM, loaded by the firmware at start-up;
// 1 = "Load TOS"; 2 = cartridge. Images: S0..S3; S1 takes floppy B (.ST)
// or the CD-ROM (.ISO), depending on the size (falcon_sd_bridge).
localparam CONF_STR = {
	"FALCON;;",
	"F,IMGROM,Load TOS;",
	"F,STCIMGROM,Load Cartridge;",
	"S0U,ST ,Floppy A:;",
	"S1U,ST ISO,Floppy B / CD:;",
	"S2U,VHDIMGHDF,IDE Master;",
	"S3U,VHDIMGHDF,SCSI 0;",
	"O12,Monitor,VGA,RGB,TV,Mono;",
	"O3,ST-RAM,14 MB,4 MB;",
	"O9,CPU,32 MHz turbo,Falcon 16 MHz;",
	"O45,Scanlines,Off,25%,50%,75%;",
	"OAB,MIDI,Internal,Jacks,Both,Loop test;",
	"R50,Save NVRAM;",
	"T0,Reset;",
	"T7,Cold Reset;",
	"V,v",`BUILD_DATE
};

/////////////////  CLOCKS  /////////////////////////
wire clk_sys;      // 32.035 MHz: CPU, chipset, DSP
wire clk_mem;      // 96.10 MHz: SDRAM (SDRAM_CLK is this clock inverted)
wire clk_rd;       // 96.10 MHz delayed: captures the SDRAM read data
wire clk_pix;      // 25.170 MHz: pixel clock of the VGA modes (falcon_vga_resync),
                   // 33/42 of clk_sys, from the same VCO (pll_falcon)
wire pll_locked;

pll_falcon pll
(
	.inclk0(CLOCK_50),
	.c0(clk_sys),
	.c1(clk_mem),
	.c2(clk_rd),
	.c3(clk_pix),
	.locked(pll_locked)
);

// SDRAM_CLK is clk_mem inverted, driven by a DDR register of the pin itself
// (the high level of the clock drives a 0 and the low level a 1): it leaves
// through the same kind of register as commands and data, with matched
// delays, and the SDRAM sees them at mid-cycle.
altddio_out #(
	.extend_oe_disable("OFF"),
	.intended_device_family("Cyclone 10 LP"),
	.invert_output("OFF"),
	.lpm_hint("UNUSED"),
	.lpm_type("altddio_out"),
	.oe_reg("UNREGISTERED"),
	.power_up_high("OFF"),
	.width(1)
) sdramclk_ddr (
	.datain_h(1'b0),
	.datain_l(1'b1),
	.outclock(clk_mem),
	.dataout(SDRAM_CLK),
	.aclr(1'b0),
	.aset(1'b0),
	.oe(1'b1),
	.outclocken(1'b1),
	.sclr(1'b0),
	.sset(1'b0)
);

/////////////////  USER_IO / DATA_IO  //////////////
wire [63:0] status;
wire  [1:0] buttons;
wire        scandoubler_disable, no_csync, ypbpr;
wire [31:0] joystick_0, joystick_1;
wire [63:0] rtc_mist;

wire        key_pressed, key_extended, key_strobe;
wire  [7:0] key_code;
wire  [8:0] mouse_x, mouse_y;
wire  [7:0] mouse_flags;
wire        mouse_strobe;

wire [31:0] m_lba;
wire  [3:0] m_rd, m_wr;
wire        m_ack;
wire  [8:0] m_buff_addr;
wire  [7:0] m_dout, m_din;
wire        m_dout_strobe;
wire  [3:0] m_img_mounted;
wire [63:0] img_size;

wire       midi_tx, midi_rx, midi_strobe;
wire [7:0] midi_data;

user_io #(
	.STRLEN($size(CONF_STR)>>3),
	.SD_IMAGES(4),
	.SERIAL_CHANNEL(3'd1),           // firmware MIDI channel
	.FEATURES(32'h0 | (BIG_OSD << 13))
) user_io (
	.clk_sys(clk_sys),
	.clk_sd(clk_sys),
	.SPI_SS_IO(CONF_DATA0),
	.SPI_CLK(SPI_SCK),
	.SPI_MOSI(SPI_DI),
	.SPI_MISO(SPI_DO),
	.conf_str(CONF_STR),
	.status(status),
	.buttons(buttons),
	.serial_data(midi_data),
	.serial_strobe(midi_strobe),
	.scandoubler_disable(scandoubler_disable),
	.ypbpr(ypbpr),
	.no_csync(no_csync),
	.joystick_0(joystick_0),
	.joystick_1(joystick_1),
	.rtc(rtc_mist),
	.key_strobe(key_strobe),
	.key_pressed(key_pressed),
	.key_extended(key_extended),
	.key_code(key_code),
	.mouse_x(mouse_x),
	.mouse_y(mouse_y),
	.mouse_flags(mouse_flags),
	.mouse_strobe(mouse_strobe),
	.ps2_kbd_clk_i(1'b1),
	.ps2_kbd_data_i(1'b1),
	.ps2_mouse_clk_i(1'b1),
	.ps2_mouse_data_i(1'b1),
	.sd_lba(m_lba),
	.sd_rd(m_rd),
	.sd_wr(m_wr),
	.sd_ack(m_ack),
	.sd_ack_conf(),
	.sd_ack_x(),
	.sd_conf(1'b0),
	.sd_sdhc(1'b1),
	.sd_dout(m_dout),
	.sd_dout_strobe(m_dout_strobe),
	.sd_din(m_din),
	.sd_din_strobe(),
	.sd_buff_addr(m_buff_addr),
	.img_mounted(m_img_mounted),
	.img_size(img_size)
);

wire        ioctl_download;
wire        ioctl_upload;
wire  [7:0] ioctl_din;
wire  [7:0] ioctl_index;
wire        ioctl_wr;
wire [26:0] ioctl_addr;
wire  [7:0] ioctl_dout;

data_io data_io (
	.clk_sys(clk_sys),
	.SPI_SCK(SPI_SCK),
	.SPI_SS2(SPI_SS2),
	.SPI_SS4(1'b1),
	.SPI_DI(SPI_DI),
	.SPI_DO(SPI_DO),
	.clkref_n(1'b0),
	.ioctl_download(ioctl_download),
	.ioctl_upload(ioctl_upload),
	.ioctl_din(ioctl_din),
	.ioctl_index(ioctl_index),
	.ioctl_wr(ioctl_wr),
	.ioctl_addr(ioctl_addr),
	.ioctl_dout(ioctl_dout)
);

/////////////////  INPUTS IN MISTER FORMAT  /////////
// ps2_key: {toggle, pressed, extended, code}
// --- OSD open: sniff the SPI command OSDCMDENABLE (0x40), like osd.v ---
reg       osd_spi_en = 1'b0;
reg [4:0] osd_cnt;
reg [7:0] osd_sbuf;
always @(posedge SPI_SCK or posedge SPI_SS3) begin
	if (SPI_SS3) osd_cnt <= 5'd0;
	else begin
		osd_sbuf <= {osd_sbuf[6:0], SPI_DI};
		if (osd_cnt < 5'd15) osd_cnt <= osd_cnt + 1'd1; else osd_cnt <= 5'd8;
		if (osd_cnt == 5'd7 && osd_sbuf[6:3] == 4'b0100) osd_spi_en <= SPI_DI;
	end
end
reg [1:0] osd_sync = 2'd0;
always @(posedge clk_sys) osd_sync <= {osd_sync[0], osd_spi_en};
wire osd_enable = osd_sync[1];

// OSD-aware keyboard: the OSD swallows the release of the key that opens it and
// TOS repeats that key's click (the "tock tock"). When the OSD opens we inject the
// break of the held key; while it is open we block makes (navigation) and let
// breaks through. The ikbd ignores a break of a key already released.
reg         kb_tgl = 1'b0;
reg   [9:0] kb_evt = 10'd0;          // {pressed, extended, code}
wire [10:0] ps2_key = {kb_tgl, kb_evt};
reg osd_en_d = 1'b0, kheld = 1'b0, kext = 1'b0, kinject = 1'b0;
reg [7:0] kcode = 8'd0;
always @(posedge clk_sys) begin
	osd_en_d <= osd_enable;
	if (osd_enable && !osd_en_d && kheld) kinject <= 1'b1;
	if (key_strobe && (!osd_enable || !key_pressed)) begin
		kb_tgl <= ~kb_tgl;
		kb_evt <= {key_pressed, key_extended, key_code};
		if (key_pressed) begin kheld <= 1'b1; kext <= key_extended; kcode <= key_code; end
		else if (key_extended == kext && key_code == kcode) kheld <= 1'b0;
	end else if (kinject) begin
		kb_tgl  <= ~kb_tgl;
		kb_evt  <= {1'b0, kext, kcode};   // break of the held key
		kinject <= 1'b0;
		kheld   <= 1'b0;
	end
end

// ps2_mouse: {toggle, dy, dx, flags}, the same PS/2 bytes
reg [24:0] ps2_mouse = 25'd0;
always @(posedge clk_sys)
	if (mouse_strobe) ps2_mouse <= {~ps2_mouse[24], mouse_y[7:0], mouse_x[7:0], mouse_flags};

// RTC: MiST gives the same 64 bits (BCD) as MiSTer; bit 64 toggles with
// every new value
reg [64:0] rtc = 65'd0;
always @(posedge clk_sys)
	if (rtc_mist != rtc[63:0]) rtc <= {~rtc[64], rtc_mist};

/////////////////  RESET AND ROM LOADING  //////////
// Same as Falcon.sv: TOS at $E00000 (indexes 0 and 1), cartridge at $FA0000
wire rom_download  = ioctl_download && (ioctl_index[5:0] <= 6'd1);
wire cart_download = ioctl_download && (ioctl_index[5:0] == 6'd2);
reg  rom_loaded = 0;
always @(posedge clk_sys) if (rom_download) rom_loaded <= 1;

// FIFO between data_io and the loader: data_io does not wait (on MiSTer the
// loader stalls hps_io with ioctl_wait), and an SDRAM write may coincide
// with a video burst and a refresh
reg  [31:0] ld_fifo [0:15];       // {address, data}
reg   [3:0] ld_wp = 4'd0, ld_rp = 4'd0;
wire        ld_empty = (ld_wp == ld_rp);
wire        ld_busy;
reg         ld_wr = 1'b0;
reg  [23:0] ld_addr;
reg   [7:0] ld_data;
wire [23:0] ld_in_addr = rom_download ? {5'b11100, ioctl_addr[18:0]} : {7'b1111101, ioctl_addr[16:0]};

always @(posedge clk_sys) begin
	ld_wr <= 1'b0;
	if (ioctl_wr && (rom_download || cart_download)) begin
		ld_fifo[ld_wp] <= {ld_in_addr, ioctl_dout};
		ld_wp <= ld_wp + 4'd1;
	end
	// falcon_memarb stores the byte on ld_wr and drops ld_busy when it takes it
	if (!ld_empty && !ld_busy && !ld_wr) begin
		{ld_addr, ld_data} <= ld_fifo[ld_rp];
		ld_rp <= ld_rp + 4'd1;
		ld_wr <= 1'b1;
	end
end
wire ld_pending = !ld_empty || ld_wr || ld_busy;

// A TOS in RAM (TOS 4.92) starts with move #$2700,sr
reg [31:0] rom_head = 0;
always @(posedge clk_sys)
	if (rom_download && ioctl_wr && ioctl_addr < 27'd4)
		rom_head <= {rom_head[23:0], ioctl_dout};
wire ram_tos = (rom_head == 32'h46FC2700);

reg [7:0] por_cnt = 0;
wire      por = ~&por_cnt;
always @(posedge clk_sys) if (por && pll_locked) por_cnt <= por_cnt + 1'd1;

// CPU change in the OSD: the mode does not change while the machine runs
// (falcon_cpubus would hang). ~33 ms cold reset; the new mode (cpu_turbo_q)
// is applied half way through the reset.
reg  [1:0] cpu_sel_s = 2'b00;
reg        cpu_sel_q = 1'b0;
reg        cpu_turbo_q = 1'b1;
reg [19:0] cpu_chg_cnt = 20'd0;
always @(posedge clk_sys) begin
	cpu_sel_s <= {cpu_sel_s[0], status[9]};
	if (por) begin
		cpu_sel_q <= cpu_sel_s[1]; cpu_turbo_q <= ~cpu_sel_s[1]; cpu_chg_cnt <= 20'd0;
	end else begin
		if (cpu_sel_q != cpu_sel_s[1]) begin cpu_sel_q <= cpu_sel_s[1]; cpu_chg_cnt <= 20'hFFFFF; end
		else if (|cpu_chg_cnt) cpu_chg_cnt <= cpu_chg_cnt - 20'd1;
		if (cpu_chg_cnt == 20'h80000) cpu_turbo_q <= ~cpu_sel_q;
	end
end
wire cpu_chg_rst = |cpu_chg_cnt;

wire cold_reset = por | status[7] | rom_download | cpu_chg_rst;
wire reset      = cold_reset | status[0] | buttons[1] |
                  rom_download | cart_download | ld_pending | ~rom_loaded;

/////////////////  NVRAM (FALCON.RAM)  ///////////
// Bytes 14..63 of the MC146818 (50, hatari.nvram format). The MiST firmware sends
// <CORE>.RAM when it loads the core (data_io, index $FF) and saves it with the
// "R50,Save NVRAM" OSD entry (data_io upload). It is written once the default
// image is ready (nv_ready) and only if all 50 bytes arrived.
wire        nv_ready;
wire  [7:0] nv_dout;
reg   [5:0] nv_addr_w = 6'd0;
reg   [7:0] nv_din = 8'd0;
reg         nv_wr = 1'b0;
wire  [5:0] nv_addr = ioctl_upload ? ioctl_addr[5:0] : nv_addr_w;
assign      ioctl_din = (ioctl_addr < 27'd50) ? nv_dout : 8'h00;

wire        nvr_dl = ioctl_download && (ioctl_index == 8'hFF);
reg   [7:0] nvr_buf [0:49];
reg         nvr_dl_d = 1'b0, nvr_have = 1'b0, nvr_run = 1'b0;
reg   [5:0] nvr_n = 6'd0;
always @(posedge clk_sys) begin
	nvr_dl_d <= nvr_dl;
	nv_wr    <= 1'b0;
	if (nvr_dl && !nvr_dl_d) nvr_n <= 6'd0;
	if (nvr_dl && ioctl_wr && ioctl_addr < 27'd50) begin
		nvr_buf[ioctl_addr[5:0]] <= ioctl_dout;
		if (ioctl_addr[5:0] == 6'd49) nvr_n <= 6'd50;
	end
	if (!nvr_dl && nvr_dl_d && nvr_n == 6'd50) nvr_have <= 1'b1;
	if (nvr_have && nv_ready && !nvr_run) begin nvr_run <= 1'b1; nv_addr_w <= 6'd0; end
	if (nvr_run && !ioctl_upload) begin
		nv_din  <= nvr_buf[nv_addr_w];
		nv_wr   <= 1'b1;
		if (nv_wr) begin
			if (nv_addr_w == 6'd49) begin nvr_run <= 1'b0; nvr_have <= 1'b0; nv_wr <= 1'b0; end
			else begin nv_addr_w <= nv_addr_w + 6'd1; nv_wr <= 1'b0; end
		end
	end
end

/////////////////  FALCON  ////////////////////////
wire  [7:0] r, g, b;
wire        hs, vs, hblank, vblank, ce_pix;
wire signed [15:0] audio_l, audio_r;
wire        fdd_led, hdd_led;

wire  [6:0] img_mounted;
wire [63:0] c_img_size;
wire [31:0] sd_lba [7];
wire  [6:0] sd_rd, sd_wr, sd_ack;
wire  [5:0] sd_blk_cnt [7];
wire [13:0] sd_buff_addr;
wire  [7:0] sd_buff_dout;
wire  [7:0] sd_buff_din [7];
wire        sd_buff_wr;

wire        DDRAM_BUSY, DDRAM_DOUT_READY, DDRAM_RD, DDRAM_WE;
wire  [7:0] DDRAM_BURSTCNT, DDRAM_BE;
wire [28:0] DDRAM_ADDR;
wire [63:0] DDRAM_DOUT, DDRAM_DIN;

// monitor: the value of $FF8006 (00 mono, 01 RGB, 10 VGA, 11 TV)
wire [1:0] monitor = status[2:1] == 2'd0 ? 2'b10 : status[2:1] == 2'd1 ? 2'b01 :
                     status[2:1] == 2'd2 ? 2'b11 : 2'b00;

wire        mb_req, mb_we, mb_ack;
wire [23:1] mb_addr;
wire  [1:0] mb_be;
wire [15:0] mb_wdata, mb_rdata;

falcon_system #(.CLK_HZ(32000000)) system
(
	.mb_req(mb_req), .mb_we(mb_we), .mb_addr(mb_addr), .mb_be(mb_be),
	.mb_wdata(mb_wdata), .mb_rdata(mb_rdata), .mb_ack(mb_ack),

	.clk(clk_sys),
	.reset(reset),
	.cold_reset(cold_reset),
	.por(por),

	.ram_mb(status[3] ? 4'd4 : 4'd14),
	.ram_tos(ram_tos),
	.monitor(monitor),
	.cpu_turbo(cpu_turbo_q),
	.tstat_en(1'b0),

	.ld_wr(ld_wr),
	.ld_addr(ld_addr),
	.ld_data(ld_data),
	.ld_busy(ld_busy),

	.ps2_key(ps2_key),
	.ps2_mouse(ps2_mouse),
	.joy0(joystick_0),
	.joy1(joystick_1),
	.ana0(16'd0),
	.ana1(16'd0),
	.rtc(rtc),
	.nv_init(1'b0), .nv_ready(nv_ready), .nv_addr(nv_addr),
	.nv_dout(nv_dout), .nv_din(nv_din), .nv_wr(nv_wr), .nv_changed(),

	.img_mounted(img_mounted),
	.img_readonly(1'b0),
	.img_size(c_img_size),
	.sd_lba(sd_lba),
	.sd_rd(sd_rd),
	.sd_wr(sd_wr),
	.sd_ack(sd_ack),
	.sd_buff_addr(sd_buff_addr),
	.sd_blk_cnt(sd_blk_cnt),
	.sd_buff_dout(sd_buff_dout),
	.sd_buff_din(sd_buff_din),
	.sd_buff_wr(sd_buff_wr),

	.r(r), .g(g), .b(b),
	.hsync(hs), .vsync(vs), .hblank(hblank), .vblank(vblank), .ce_pix(ce_pix),

	.audio_l(audio_l),
	.audio_r(audio_r),

	.midi_rx(midi_rx),
	.midi_tx(midi_tx),
	.ser_rx(1'b1),
	.ser_tx(),

	.fdd_led(fdd_led),
	.hdd_led(hdd_led),

	.DDRAM_BUSY(DDRAM_BUSY),
	.DDRAM_BURSTCNT(DDRAM_BURSTCNT),
	.DDRAM_ADDR(DDRAM_ADDR),
	.DDRAM_DOUT(DDRAM_DOUT),
	.DDRAM_DOUT_READY(DDRAM_DOUT_READY),
	.DDRAM_RD(DDRAM_RD),
	.DDRAM_DIN(DDRAM_DIN),
	.DDRAM_BE(DDRAM_BE),
	.DDRAM_WE(DDRAM_WE)
);

falcon_sd_bridge sd_bridge
(
	.clk(clk_sys),
	.reset(por),
	.c_lba(sd_lba),
	.c_rd(sd_rd),
	.c_wr(sd_wr),
	.c_blk_cnt(sd_blk_cnt),
	.c_ack(sd_ack),
	.c_buff_addr(sd_buff_addr),
	.c_buff_dout(sd_buff_dout),
	.c_buff_wr(sd_buff_wr),
	.c_buff_din(sd_buff_din),
	.c_img_mounted(img_mounted),
	.c_img_size(c_img_size),
	.m_lba(m_lba),
	.m_rd(m_rd),
	.m_wr(m_wr),
	.m_ack(m_ack),
	.m_buff_addr(m_buff_addr),
	.m_dout(m_dout),
	.m_dout_strobe(m_dout_strobe),
	.m_din(m_din),
	.m_img_mounted(m_img_mounted),
	.m_img_size(img_size)
);

/////////////////  68882 FPU ON THE LYRA (v0.2)  ///
// The bridge mailbox ($E90000) is served by the Lyra over the ARM bus rev21.
// The bridge reaches it by its own path (mb_*, v0.5); the core's memory goes
// through falcon_fpu_mbox_lyra untouched. Build WITHOUT FALCON_NO_FPU.
wire        S_BUSY, S_DOUT_READY, S_RD, S_WE;
wire  [7:0] S_BURSTCNT, S_BE;
wire [28:0] S_ADDR;
wire [63:0] S_DOUT, S_DIN;

// Bidirectional ARM_D (the FPGA only drives it on reads, pi_d_oe)
wire [15:0] arm_d_o;
wire        arm_d_oe;
assign ARM_D = arm_d_oe ? arm_d_o : 16'bz;

falcon_fpu_mbox_lyra fpu_mbox (
	.clk(clk_sys),
	.reset(por),            // the Lyra link is not reset with the machine (v0.5)
	.m_req(mb_req), .m_we(mb_we), .m_addr(mb_addr), .m_be(mb_be),
	.m_wdata(mb_wdata), .m_rdata(mb_rdata), .m_ack(mb_ack),
	.c_BUSY(DDRAM_BUSY),
	.c_BURSTCNT(DDRAM_BURSTCNT),
	.c_ADDR(DDRAM_ADDR),
	.c_DOUT(DDRAM_DOUT),
	.c_DOUT_READY(DDRAM_DOUT_READY),
	.c_RD(DDRAM_RD),
	.c_DIN(DDRAM_DIN),
	.c_BE(DDRAM_BE),
	.c_WE(DDRAM_WE),
	.s_BUSY(S_BUSY),
	.s_BURSTCNT(S_BURSTCNT),
	.s_ADDR(S_ADDR),
	.s_DOUT(S_DOUT),
	.s_DOUT_READY(S_DOUT_READY),
	.s_RD(S_RD),
	.s_DIN(S_DIN),
	.s_BE(S_BE),
	.s_WE(S_WE),
	.pi_d_i(ARM_D),
	.pi_d_o(arm_d_o),
	.pi_d_oe(arm_d_oe),
	.pi_req(ARM_REQ),
	.pi_wr(ARM_WR),
	.pi_ack(ARM_ACK),
	.pi_irq(ARM_IRQ),
	.pi_ready(ARM_READY)
);

/////////////////  SDRAM  /////////////////////////
falcon_sdram sdram
(
	.clk(clk_sys),
	.clk_mem(clk_mem),
	.clk_rd(clk_rd),
	.init(~pll_locked),

	.DDRAM_BUSY(S_BUSY),
	.DDRAM_BURSTCNT(S_BURSTCNT),
	.DDRAM_ADDR(S_ADDR),
	.DDRAM_DOUT(S_DOUT),
	.DDRAM_DOUT_READY(S_DOUT_READY),
	.DDRAM_RD(S_RD),
	.DDRAM_DIN(S_DIN),
	.DDRAM_BE(S_BE),
	.DDRAM_WE(S_WE),

	.SDRAM_A(SDRAM_A),
	.SDRAM_DQ(SDRAM_DQ),
	.SDRAM_DQML(SDRAM_DQML),
	.SDRAM_DQMH(SDRAM_DQMH),
	.SDRAM_nWE(SDRAM_nWE),
	.SDRAM_nCAS(SDRAM_nCAS),
	.SDRAM_nRAS(SDRAM_nRAS),
	.SDRAM_nCS(SDRAM_nCS),
	.SDRAM_BA(SDRAM_BA),
	.SDRAM_CKE(SDRAM_CKE)
);

/////////////////  VIDEO  /////////////////////////
// While the machine is in reset (no TOS loaded, or loading one) the Videl
// gives no syncs, and on MiST the OSD is drawn over the core's video:
// without syncs there is no OSD and no way to load a TOS. This does not
// happen on MiSTer because the scaler draws the OSD. Meanwhile we output a
// black 31.25 kHz / 59.5 Hz picture (32 MHz / 1024 / 525) with its OSD.
reg  [9:0] fb_h = 10'd0, fb_v = 10'd0;
reg        fb_hs = 1'b1, fb_vs = 1'b1, fb_hb = 1'b1, fb_vb = 1'b1;
always @(posedge clk_sys) begin
	fb_h <= fb_h + 10'd1;
	if (&fb_h) fb_v <= (fb_v == 10'd524) ? 10'd0 : fb_v + 10'd1;
	fb_hb <= (fb_h >= 10'd800);
	fb_hs <= ~(fb_h >= 10'd832 && fb_h < 10'd928);
	fb_vb <= (fb_v >= 10'd480);
	fb_vs <= ~(fb_v >= 10'd490 && fb_v < 10'd492);
end

reg fb = 1'b1;
always @(posedge clk_sys) fb <= reset;

wire [5:0] v_r  = fb ? 6'd0 : r[7:2];
wire [5:0] v_g  = fb ? 6'd0 : g[7:2];
wire [5:0] v_b  = fb ? 6'd0 : b[7:2];
wire       v_hs = fb ? fb_hs : hs;
wire       v_vs = fb ? fb_vs : vs;
wire       v_hb = fb ? fb_hb : hblank;
wire       v_vb = fb ? fb_vb : vblank;

// In VGA and mono the Videl already gives 31 kHz or more (SM124: 71 Hz): no
// scandoubler, and separate H and V. In RGB and TV (15 kHz) the scandoubler
// follows the firmware option.
wire native_hi = (monitor == 2'b10) || (monitor == 2'b00) || fb;
wire sd_off    = scandoubler_disable | native_hi;

// Direct path (clk_sys): modes based on 32 MHz (RGB, TV, mono) and the
// fallback picture
wire [5:0] d_r, d_g, d_b;
wire       d_hs, d_vs;

mist_video #(
	.COLOR_DEPTH(6),
	.SD_HCNT_WIDTH(11),
	.USE_BLANKS(1'b1),
	.OUT_COLOR_DEPTH(6),
	.BIG_OSD(BIG_OSD)
) mist_video (
	.clk_sys(clk_sys),
	.SPI_SCK(SPI_SCK),
	.SPI_SS3(SPI_SS3),
	.SPI_DI(SPI_DI),
	.R(v_r), .G(v_g), .B(v_b),
	.HBlank(v_hb), .VBlank(v_vb),
	.HSync(v_hs), .VSync(v_vs),
	.VGA_R(d_r), .VGA_G(d_g), .VGA_B(d_b),
	.VGA_VS(d_vs), .VGA_HS(d_hs),
	.ce_divider(3'd1),
	.scandoubler_disable(sd_off),
	.no_csync(no_csync | native_hi),
	.scanlines(status[5:4]),
	.ypbpr(ypbpr),
	.rotate(2'b00),
	.blend(1'b0)
);

// VGA path (clk_pix): modes based on 25.175 MHz go through a FIFO and come
// out with a uniform pixel clock (see falcon_vga_resync)
wire       use25;
wire [5:0] p_r, p_g, p_b;
wire       p_hs, p_vs, p_hb, p_vb;

falcon_vga_resync vga_resync
(
	.clk(clk_sys),
	.reset(fb),
	.ce_pix(ce_pix),
	.r_in(r[7:2]), .g_in(g[7:2]), .b_in(b[7:2]),
	.hs_in(hs), .vs_in(vs), .hb_in(hblank), .vb_in(vblank),
	.crop(1'b0),
	.use25(use25),
	.clk_pix(clk_pix),
	.r(p_r), .g(p_g), .b(p_b),
	.hs(p_hs), .vs(p_vs), .hb(p_hb), .vb(p_vb)
);

wire [5:0] v25_r, v25_g, v25_b;
wire       v25_hs, v25_vs;

mist_video #(
	.COLOR_DEPTH(6),
	.SD_HCNT_WIDTH(11),
	.USE_BLANKS(1'b1),
	.OUT_COLOR_DEPTH(6),
	.BIG_OSD(BIG_OSD)
) mist_video_vga (
	.clk_sys(clk_pix),
	.SPI_SCK(SPI_SCK),
	.SPI_SS3(SPI_SS3),
	.SPI_DI(SPI_DI),
	.R(p_r), .G(p_g), .B(p_b),
	.HBlank(p_hb), .VBlank(p_vb),
	.HSync(p_hs), .VSync(p_vs),
	.VGA_R(v25_r), .VGA_G(v25_g), .VGA_B(v25_b),
	.VGA_VS(v25_vs), .VGA_HS(v25_hs),
	.ce_divider(3'd1),
	.scandoubler_disable(1'b1),
	.no_csync(1'b1),
	.scanlines(2'b00),
	.ypbpr(1'b0),
	.rotate(2'b00),
	.blend(1'b0)
);

// to the pins: both paths already come from registers; the switch is static.
// The v7.F has RGB888: the Falcon's 6 bits (6:6:6 palette) are completed by
// repeating the high ones, so white is 255 and black is 0.
wire [5:0] o_r = use25 ? v25_r : d_r;
wire [5:0] o_g = use25 ? v25_g : d_g;
wire [5:0] o_b = use25 ? v25_b : d_b;
assign VGA_R  = {o_r, o_r[5:4]};
assign VGA_G  = {o_g, o_g[5:4]};
assign VGA_B  = {o_b, o_b[5:4]};
assign VGA_HS = use25 ? v25_hs : d_hs;
assign VGA_VS = use25 ? v25_vs : d_vs;

/////////////////  MIDI  //////////////////////////
wire signed [15:0] mix_l, mix_r;
wire midi_pin_tx, midi_pin_oe;
falcon_midi midi (
	.clk(clk_sys),
	.reset(reset),
	.sel(status[11:10]),
	.acia_tx(midi_tx),
	.acia_rx(midi_rx),
	.pin_rx(MIDI_RX),
	.pin_tx(midi_pin_tx),
	.pin_tx_oe(midi_pin_oe),
	.ser_data(midi_data),
	.ser_strobe(midi_strobe),
	.i2s_bck(SYN_BCK),
	.i2s_lrck(SYN_LRCK),
	.i2s_sd(SYN_DATA),
	.in_l(audio_l),
	.in_r(audio_r),
	.out_l(mix_l),
	.out_r(mix_r)
);
// high impedance unless the jacks are used: that pin also goes to the WiFi
assign MIDI_TX = midi_pin_oe ? midi_pin_tx : 1'bZ;

/////////////////  AUDIO  /////////////////////////
i2s i2s (
	.reset(1'b0),
	.clk(clk_sys),
	.clk_rate(32'd32_000_000),
	.sclk(I2S_BCK),
	.lrclk(I2S_LRCK),
	.sdata(I2S_DATA),
	.left_chan(mix_l),
	.right_chan(mix_r)
);

// Analogue output of the board (RC filter on AUDIO_L/AUDIO_R).
// Hybrid PWM/sigma-delta DAC by A.M.Robinson (it dumps the accumulator every
// 256 cycles to kill idle tones: no ticking in silence). 96 MHz clock
// (clk_mem, 3x clk_sys from the same VCO) for a clean carrier (~3.1 MHz).
// The signed input is converted to centred unsigned (the top bit is
// inverted).
hybrid_pwm_sd sd (
	.clk(clk_mem),
	.terminate(1'b0),
	.d_l({~mix_l[15], mix_l[14:0]}),
	.d_r({~mix_r[15], mix_r[14:0]}),
	.q_l(AUDIO_L),
	.q_r(AUDIO_R)
);

// Board LED, active low: floppy or hard disk
assign LED = ~(fdd_led | hdd_led);

endmodule
