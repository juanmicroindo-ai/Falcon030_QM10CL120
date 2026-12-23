//============================================================================
// Falcon030 for Poseidon - hps_io (MiSTer) disk images on top of
// user_io (MiST)
//
// The MiSTer Falcon uses seven hps_io slots:
//   0 Floppy A, 1 Floppy B, 2 IDE master, 3 IDE slave, 4..6 SCSI ID 0..2
//   (ID 2 is the CD-ROM)
// The MiST firmware supports four images. These remain:
//   MiST 0 -> 0 (Floppy A)
//   MiST 1 -> 1 (Floppy B) or 6 (CD-ROM, SCSI ID 2), depending on the image
//             size when mounted: up to 3 MB it is a floppy (.ST), larger is a
//             CD (.ISO, 2048-byte blocks); the other drive is ejected
//   MiST 2 -> 2 (IDE master)
//   MiST 3 -> 4 (SCSI ID 0)
// On the TT030 (TT = 1, no IDE) the last two are the two SCSI disks:
//   MiST 2 -> 4 (SCSI ID 0)
//   MiST 3 -> 5 (SCSI ID 1)
//
// Differences handled here:
//   - hps_io has one sd_lba and one sd_ack per slot; user_io, one for all.
//   - SCSI asks for several blocks at once (sd_blk_cnt, up to 32) and
//     sd_buff_addr carries the block in its high bits. MiST goes block by
//     block: they are requested one after another and the core's ack is held
//     for the whole request, with the block number in sd_buff_addr.
//   - The SCSI "window" reads (LBA 0x7E000000 | unit<<20 |
//     flags<<16 | op<<8 | arg) are answered on MiSTer by the modified Main.
//     This module answers them here (reply at byte 0, length in bytes
//     510-511):
//       READ TOC (43), CD: one data track (1, LBA 0) and the lead-out, in
//                 LBA or MSF; format 0 (TOC) and 1 (session)
//       MODE SENSE(6) (1A) and (10) (5A): header and block descriptor
//                 (2048 bytes on the CD, 512 on disks), no pages
//     The rest (INQUIRY, READ CAPACITY, READ SUB-CHANNEL...) gets length
//     0, "no reply": the core uses its own or gives CHECK CONDITION. Window
//     writes (0x7D..., MODE SELECT, PLAY AUDIO) are accepted with no
//     data.
//============================================================================
`default_nettype none

module falcon_sd_bridge #(
	parameter bit TT = 0                // 1: TT030, images 2 and 3 on SCSI 0 and 1
) (
	input  wire        clk,
	input  wire        reset,

	// core side (MiSTer hps_io)
	input  wire [31:0] c_lba [7],
	input  wire  [6:0] c_rd,
	input  wire  [6:0] c_wr,
	input  wire  [5:0] c_blk_cnt [7],
	output reg   [6:0] c_ack = 7'd0,
	output wire [13:0] c_buff_addr,
	output wire  [7:0] c_buff_dout,
	output wire        c_buff_wr,
	input  wire  [7:0] c_buff_din [7],
	output reg   [6:0] c_img_mounted = 7'd0,
	output reg  [63:0] c_img_size,

	// user_io side (MiST, 4 images)
	output reg  [31:0] m_lba,
	output reg   [3:0] m_rd = 4'd0,
	output reg   [3:0] m_wr = 4'd0,
	input  wire        m_ack,
	input  wire  [8:0] m_buff_addr,
	input  wire  [7:0] m_dout,
	input  wire        m_dout_strobe,
	output wire  [7:0] m_din,
	input  wire  [3:0] m_img_mounted,
	input  wire [63:0] m_img_size
);

//---------------------------------------------------------------------------
// Mounting: Floppy B or CD-ROM on MiST image 1
//---------------------------------------------------------------------------
reg        cd1 = 1'b0;              // image 1 is the CD
reg [21:0] cd_blocks = 22'd0;       // 2048-byte blocks of the CD
reg  [6:0] lo_m, lo_s, lo_f;        // lead-out in MSF
reg  [1:0] mnt_ph = 2'd0;
reg [63:0] mnt_size;
reg        mnt_cd;
reg [21:0] msf_v;                   // counter for the lead-out MSF
reg        msf_run = 1'b0;

localparam [2:0] SL2 = TT ? 3'd4 : 3'd2;   // core slot of images 2 and 3
localparam [2:0] SL3 = TT ? 3'd5 : 3'd4;

function automatic [2:0] slot_of(input [1:0] m);
	case (m)
		2'd0: slot_of = 3'd0;
		2'd1: slot_of = cd1 ? 3'd6 : 3'd1;
		2'd2: slot_of = SL2;
		default: slot_of = SL3;
	endcase
endfunction

// MiST images really mounted (img_mounted is a pulse; size 0 = ejected)
reg  [3:0] m_mnt = 4'd0;
always @(posedge clk) begin
	if (m_img_mounted[0]) m_mnt[0] <= |m_img_size;
	if (m_img_mounted[1]) m_mnt[1] <= |m_img_size;
	if (m_img_mounted[2]) m_mnt[2] <= |m_img_size;
	if (m_img_mounted[3]) m_mnt[3] <= |m_img_size;
end

always @(posedge clk) begin
	c_img_mounted <= 7'd0;
	c_img_size    <= m_img_size;
	case (mnt_ph)
	2'd0: begin
		// images 0, 2 and 3 go straight through
		c_img_mounted[0] <= m_img_mounted[0];
		c_img_mounted[SL2] <= m_img_mounted[2];
		c_img_mounted[SL3] <= m_img_mounted[3];
		if (m_img_mounted[1]) begin
			mnt_size <= m_img_size;
			mnt_cd   <= (m_img_size > 64'd3_145_728);
			mnt_ph   <= 2'd1;
		end
	end
	// first the other drive is ejected (size 0) ...
	2'd1: begin
		c_img_size <= 64'd0;
		if (mnt_cd) c_img_mounted[1] <= 1'b1; else c_img_mounted[6] <= 1'b1;
		mnt_ph <= 2'd2;
	end
	// ... and then the right one is mounted
	2'd2: begin
		c_img_size <= mnt_size;
		if (mnt_cd) c_img_mounted[6] <= 1'b1; else c_img_mounted[1] <= 1'b1;
		cd1 <= mnt_cd;
		if (mnt_cd) begin
			cd_blocks <= mnt_size[32:11];
			msf_v     <= mnt_size[32:11] + 22'd150;
			lo_m <= 7'd0; lo_s <= 7'd0;
			msf_run   <= 1'b1;
		end
		mnt_ph <= 2'd0;
	end
	default: mnt_ph <= 2'd0;
	endcase

	// lead-out MSF: minutes of 4500 sectors, seconds of 75
	if (msf_run && mnt_ph == 2'd0) begin
		if (msf_v >= 22'd4500) begin msf_v <= msf_v - 22'd4500; lo_m <= lo_m + 7'd1; end
		else if (msf_v >= 22'd75) begin msf_v <= msf_v - 22'd75; lo_s <= lo_s + 7'd1; end
		else begin lo_f <= msf_v[6:0]; msf_run <= 1'b0; end
	end
end

//---------------------------------------------------------------------------
// Transfers
//---------------------------------------------------------------------------
localparam [2:0] S_IDLE = 3'd0, S_REQ = 3'd1, S_XFER = 3'd2, S_NEXT = 3'd3,
                 S_FAKE = 3'd4, S_END = 3'd5;
reg  [2:0] st = S_IDLE;
reg  [1:0] mi;                    // MiST image in progress
reg  [2:0] cs;                    // core slot in progress
reg        we;
reg  [5:0] nblk, blk;
reg [31:0] lba0;
reg        ack_d;

// window reply: 20 bytes and its length
reg  [8:0] f_addr;
reg        f_wr = 1'b0;
reg        f_ph;
reg [159:0] resp;
reg  [7:0] rlen;
wire [7:0] f_byte = (f_addr < 9'd20) ? resp[159 - 8 * f_addr[4:0] -: 8] :
                    (f_addr == 9'd511) ? rlen : 8'h00;

wire       fake = (st == S_FAKE);
assign c_buff_addr = {blk[4:0], fake ? f_addr : m_buff_addr};
assign c_buff_dout = fake ? f_byte : m_dout;
assign c_buff_wr   = fake ? f_wr : (m_dout_strobe && st == S_XFER);
assign m_din       = c_buff_din[cs];

// pending request per MiST image (lowest first)
wire [2:0] s1 = cd1 ? 3'd6 : 3'd1;
// only slots with a mounted image are passed to MiST: with no image in slot 0 the
// MiST firmware would write raw to the physical SD card (that wiped a card, 2026-12-20)
wire [3:0] want = { c_rd[SL3] | c_wr[SL3], c_rd[SL2] | c_wr[SL2], c_rd[s1] | c_wr[s1], c_rd[0] | c_wr[0] } & m_mnt;
wire [1:0] wsel = want[0] ? 2'd0 : want[1] ? 2'd1 : want[2] ? 2'd2 : 2'd3;
wire [2:0] wslot = slot_of(wsel);
// requests of slots with no MiST image behind (SCSI 1, the CD-ROM without .ISO
// or floppy B with the CD mounted): answered with an empty block, like
// MiSTer's Main for a slot without image; otherwise the SCSI target (the
// CD-ROM always answers selection) keeps waiting and blocks the bus
wire [6:0] mapped = (m_mnt[0] ? 7'b1 << 0 : 7'd0) | (m_mnt[1] ? 7'b1 << s1 : 7'd0) |
                    (m_mnt[2] ? 7'b1 << SL2 : 7'd0) | (m_mnt[3] ? 7'b1 << SL3 : 7'd0);
wire [6:0] orphan = (c_rd | c_wr) & ~mapped & ~c_ack;
wire [2:0] oslot  = orphan[0] ? 3'd0 : orphan[1] ? 3'd1 : orphan[3] ? 3'd3 : orphan[4] ? 3'd4 :
                    orphan[5] ? 3'd5 : orphan[6] ? 3'd6 : 3'd2;
wire [31:0] wlba = c_lba[wslot];
wire       wwin = (wslot >= 3'd4) && (wlba[31:24] == 8'h7D || wlba[31:24] == 8'h7E);   // SCSI 0, 1 or CD
reg  [2:0] end_cnt;

// window replies
wire [7:0] w_op   = wlba[15:8];
wire [3:0] w_fl   = wlba[19:16];
wire [7:0] w_arg  = wlba[7:0];
wire       w_cd   = (wslot == 3'd6);
wire [31:0] lo_lba = {10'd0, cd_blocks};
wire [31:0] lo_msf = {8'd0, 1'b0, lo_m, 1'b0, lo_s, 1'b0, lo_f};
wire [31:0] lo_adr = w_fl[0] ? lo_msf : lo_lba;
wire [31:0] t1_adr = w_fl[0] ? 32'h0000_0200 : 32'd0;     // track 1: LBA 0 = 00:02:00
wire [7:0] wp     = w_cd ? 8'h80 : 8'h00;                  // the CD is read-only
wire [23:0] blen  = w_cd ? 24'd2048 : 24'd512;

always @(posedge clk) begin
	ack_d <= m_ack;
	f_wr  <= 1'b0;

	if (reset) begin
		st    <= S_IDLE;
		c_ack <= 7'd0;
		m_rd  <= 4'd0;
		m_wr  <= 4'd0;
	end else case (st)

	S_IDLE:
		if (!(|want) && (|orphan)) begin
			cs      <= oslot;
			nblk    <= c_blk_cnt[oslot];
			blk     <= 6'd0;
			end_cnt <= 3'd0;
			c_ack[oslot] <= 1'b1;
			f_addr  <= 9'd0;
			f_ph    <= 1'b0;
			resp    <= 160'd0;
			rlen    <= 8'd0;
			st      <= c_wr[oslot] ? S_END : S_FAKE;
		end else if (|want) begin
			mi   <= wsel;
			cs   <= wslot;
			we   <= c_wr[wslot];
			nblk <= c_blk_cnt[wslot];
			blk  <= 6'd0;
			lba0 <= wlba;
			end_cnt <= 3'd0;
			// hps_io: ack rises at the start and the core drops rd/wr when it sees it
			c_ack[wslot] <= 1'b1;
			if (wwin) begin
				f_addr <= 9'd0;
				f_ph   <= 1'b0;
				resp   <= 160'd0;
				rlen   <= 8'd0;
				if (w_op == 8'h43 && w_cd && w_fl[2:1] == 2'd0 && w_arg <= 8'd1) begin
					// TOC: track 1 and lead-out
					resp <= {16'd18, 8'd1, 8'd1,
					         8'd0, 8'h14, 8'd1, 8'd0, t1_adr,
					         8'd0, 8'h14, 8'hAA, 8'd0, lo_adr};
					rlen <= 8'd20;
				end else if (w_op == 8'h43 && w_cd && w_fl[2:1] == 2'd0) begin
					// TOC from a later track: lead-out only
					resp <= {16'd10, 8'd1, 8'd1,
					         8'd0, 8'h14, 8'hAA, 8'd0, lo_adr, 64'd0};
					rlen <= 8'd12;
				end else if (w_op == 8'h43 && w_cd && w_fl[2:1] == 2'd1) begin
					// session information: one session, starting at track 1
					resp <= {16'd10, 8'd1, 8'd1,
					         8'd0, 8'h14, 8'd1, 8'd0, t1_adr, 64'd0};
					rlen <= 8'd12;
				end else if (w_op == 8'h1A) begin
					// MODE SENSE(6): header (4) and, without DBD, one descriptor (8)
					if (w_fl[0]) begin resp <= {8'd3, 8'd0, wp, 8'd0, 128'd0}; rlen <= 8'd4; end
					else begin
						resp <= {8'd11, 8'd0, wp, 8'd8, 32'd0, 8'd0, blen, 64'd0};
						rlen <= 8'd12;
					end
				end else if (w_op == 8'h5A) begin
					// MODE SENSE(10): header (8) and, without DBD, one descriptor (8)
					if (w_fl[0]) begin resp <= {16'd6, 8'd0, wp, 32'd0, 96'd0}; rlen <= 8'd8; end
					else begin
						resp <= {16'd14, 8'd0, wp, 16'd0, 16'd8, 32'd0, 8'd0, blen, 32'd0};
						rlen <= 8'd16;
					end
				end
				st <= c_wr[wslot] ? S_END : S_FAKE;
			end else
				st <= S_REQ;
		end

	// request a block from user_io and wait for it to start
	S_REQ: begin
		m_lba <= lba0 + {26'd0, blk};
		if (we) m_wr[mi] <= 1'b1; else m_rd[mi] <= 1'b1;
		if (m_ack && !ack_d) begin
			m_rd <= 4'd0;
			m_wr <= 4'd0;
			st   <= S_XFER;
		end
	end

	// bytes go straight through; the block ends when ack drops
	S_XFER:
		if (!m_ack && ack_d) st <= S_NEXT;

	S_NEXT:
		if (blk == nblk) st <= S_END;
		else begin
			blk <= blk + 6'd1;
			st  <= S_REQ;
		end

	// the reply block (512 bytes, one every two cycles)
	S_FAKE: begin
		f_ph <= ~f_ph;
		if (f_ph) f_wr <= 1'b1;
		if (f_wr) begin
			f_addr <= f_addr + 9'd1;
			if (f_addr == 9'd511) begin
				if (blk == nblk) st <= S_END;
				else blk <= blk + 6'd1;
			end
		end
	end

	// the core's ack is held for a few cycles even if there was no data
	S_END: begin
		end_cnt <= end_cnt + 3'd1;
		if (&end_cnt) begin
			c_ack <= 7'd0;
			st    <= S_IDLE;
		end
	end

	default: st <= S_IDLE;
	endcase
end

endmodule

`default_nettype wire
