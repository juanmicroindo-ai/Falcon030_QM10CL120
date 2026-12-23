/* CDTEST - test and browser for the SCSI CD-ROM (ID 2) of the Falcon030 (QM10CL120 v7.F), no CD driver needed.
   Uses the SCSIDRV interface of EmuTOS 1.4 ('SCSI' cookie). ISO 9660, 2048-byte blocks. GPL v2 or later. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
static long gemdos1(short f, long a) { register long r __asm__("d0");
	__asm__ volatile("move.l %1,-(%%sp); move.w %2,-(%%sp); trap #1; addq.l #6,%%sp" : "=r"(r) : "r"(a), "r"(f) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long fcreate(const char *n) { register long r __asm__("d0");
	__asm__ volatile("clr.w -(%%sp); move.l %1,-(%%sp); move.w #0x3c,-(%%sp); trap #1; addq.l #8,%%sp" : "=r"(r) : "r"(n) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long fwrite_(short h, long n, const void *b) { register long r __asm__("d0");
	__asm__ volatile("move.l %1,-(%%sp); move.l %2,-(%%sp); move.w %3,-(%%sp); move.w #0x40,-(%%sp); trap #1; lea 12(%%sp),%%sp" : "=r"(r) : "r"(b), "r"(n), "r"(h) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long fclose_(short h) { register long r __asm__("d0");
	__asm__ volatile("move.w %1,-(%%sp); move.w #0x3e,-(%%sp); trap #1; addq.l #4,%%sp" : "=r"(r) : "r"(h) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long bconin(void) { register long r __asm__("d0");
	__asm__ volatile("move.w #2,-(%%sp); move.w #2,-(%%sp); trap #13; addq.l #4,%%sp" : "=r"(r) : : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static void puts_(const char *s) { gemdos1(9, (long)s); }
static void dec(u32 v) { char b[12]; int i = 11; b[i] = 0; do { b[--i] = '0' + v % 10; v /= 10; } while (v); puts_(b + i); }
static void hex(u32 v, int n) { char b[9]; b[n] = 0; while (n--) { b[n] = "0123456789ABCDEF"[v & 15]; v >>= 4; } puts_(b); }
static void at(int row, int col) { char b[5]; b[0] = 27; b[1] = 'Y'; b[2] = (char)(32 + row); b[3] = (char)(32 + col); b[4] = 0; puts_(b); }
static u32 peek(u32 a) { volatile u32 *p; __asm__("" : "=a"(p) : "0"(a)); return *p; }
#define hz() peek(0x4BA)
#define REV "\033p"
#define NOR "\033q"

typedef struct { u32 handle; const u8 *cdb; u16 len; void *buf; u32 n; u8 *sense; u32 tout; u16 flags; } Cmd;
static u8 *root;
static u32 handle;
static u8 sense[18], cdb[10];
static u8 *buf;
static const u32 id[2] = { 0, 2 };

static long call1(int off, u32 a) { register long r __asm__("d0"); void *f = *(void **)(root + off);
	__asm__ volatile("move.l %1,-(%%sp); jsr (%2); addq.l #4,%%sp" : "=r"(r) : "g"(a), "a"(f) : "d1","d2","a0","a1","memory","cc"); return r; }
static long rescan(short bus) { register long r __asm__("d0"); void *f = *(void **)(root + 22);
	__asm__ volatile("move.w %1,-(%%sp); jsr (%2); addq.l #2,%%sp" : "=r"(r) : "d"(bus), "a"(f) : "d1","d2","a0","a1","memory","cc"); return r; }
static long open_(short bus, u32 *max) { register long r __asm__("d0"); void *f = *(void **)(root + 26);
	__asm__ volatile("move.l %1,-(%%sp); move.l %2,-(%%sp); move.w %3,-(%%sp); jsr (%4); lea 10(%%sp),%%sp" : "=r"(r) : "d"(max), "d"(id), "d"(bus), "a"(f) : "d1","d2","a0","a1","memory","cc"); return r; }
static long in_(int len, void *b, u32 n) {
	static Cmd c; int k; long r = 0;
	for (k = 0; k < 3; k++) {
		c.handle = handle; c.cdb = cdb; c.len = (u16)len; c.buf = b; c.n = n; c.sense = sense; c.tout = 2000; c.flags = 0;
		r = call1(2, (u32)&c);
		if (r != 2) break;                      /* CHECK CONDITION: the first access may report a disc change */
	}
	return r;
}
static void cl(void) { int i; for (i = 0; i < 10; i++) cdb[i] = 0; }
static long readb(u32 lba, int n, void *b) {
	cl(); cdb[0] = 0x28; cdb[2] = (u8)(lba >> 24); cdb[3] = (u8)(lba >> 16); cdb[4] = (u8)(lba >> 8); cdb[5] = (u8)lba; cdb[8] = (u8)n;
	return in_(10, b, (u32)n * 2048);
}
static u32 be(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void err(long r) { puts_(REV " ERROR " NOR " code "); if (r < 0) puts_("-"); dec(r < 0 ? -r : r); if (r == 2) { puts_("  sense "); hex(sense[2] & 15, 1); puts_("/"); hex(sense[12], 2); } }
static void txt(const u8 *p, int n) { char b[42]; int i; if (n > 41) n = 41; for (i = 0; i < n; i++) b[i] = p[i] < 32 || p[i] > 126 ? '_' : p[i]; while (i && b[i - 1] == ' ') i--; b[i] = 0; puts_(b); }
static int key(void) { long k = bconin(); int s = (int)(k >> 16 & 0xFF), a = (int)(k & 0xFF); return s == 0x48 ? 1 : s == 0x50 ? 2 : a >= 'a' && a <= 'z' ? a - 32 : a; }
static void wait_key(void) { at(23, 1); puts_("Press a key.\033K"); key(); }
static void head(const char *s) { puts_("\033E\033f" REV " CDTEST " NOR "  Falcon030 QM10CL120 v7.F   CD-ROM SCSI ID 2"); at(2, 1); puts_(s); }

#define MAXE 1200
typedef struct { u32 lba, len; char n[14]; u8 dir; } Ent;
static Ent *E;
static int ne;
static int load(u32 lba, u32 len) {
	u32 o; int i, k;
	ne = 0;
	for (o = 0; o < len; o += 2048) {
		if (readb(lba + (o >> 11), 1, buf)) return 1;
		for (i = 0; i < 2048 && buf[i]; i += buf[i]) {
			const u8 *e = buf + i; int l = e[32];
			if (l == 1 && e[33] < 2) { if (e[33] == 0) continue; E[ne].n[0] = E[ne].n[1] = '.'; E[ne].n[2] = 0; }
			else { for (k = 0; k < l && k < 13 && e[33 + k] != ';'; k++) E[ne].n[k] = (char)e[33 + k]; if (k && E[ne].n[k - 1] == '.') k--; E[ne].n[k] = 0; }
			E[ne].lba = be(e + 6); E[ne].len = be(e + 14); E[ne].dir = e[25] & 2;
			if (++ne == MAXE) return 0;
		}
	}
	return 0;
}
#define ROWS 17
static void line(int i, int top, int sel) {
	int k;
	at(4 + i - top, 1); if (i >= ne) { puts_("\033K"); return; }
	if (sel) puts_(REV);
	puts_(" "); puts_(E[i].n); for (k = 0; E[i].n[k]; k++) ; while (k++ < 15) puts_(" "); if (E[i].dir) puts_("<folder>  "); else { dec(E[i].len); puts_(" bytes"); }
	if (sel) puts_(NOR);
	puts_("\033K");
}
static void copy(int i) {
	u32 lba = E[i].lba, n = E[i].len; long h = fcreate(E[i].n), r = 0; u32 t = hz(), tot = n;
	at(22, 1); puts_("\033KCopying "); puts_(E[i].n);
	if (h < 0) { puts_("  cannot create the file"); return; }
	while (n && !r) {
		u32 k = n > 32768 ? 32768 : n; int b = (int)((k + 2047) >> 11);
		r = readb(lba, b, buf); if (!r && fwrite_((short)h, (long)k, buf) != (long)k) r = -100;
		lba += b; n -= k;
	}
	fclose_((short)h); t = hz() - t; if (!t) t = 1;
	if (r) { puts_("  "); err(r); } else { puts_("  done"); if (tot > 65535) { puts_(", "); dec(tot / 1024 * 200 / t); puts_(" KB/s"); } }
}
static void browse(u32 lba, u32 len) {
	int top = 0, sel = 0, i, k, full = 1, old;
	if (load(lba, len)) { at(22, 1); err(1); wait_key(); return; }
	while (1) {
		if (full) { head("Arrows: move   Return: open   C: copy to disk   ESC: back\033K"); for (i = 0; i < ROWS; i++) line(top + i, top, top + i == sel); full = 0; }
		k = key(); old = sel;
		if (k == 27) return;
		if (k == 1 && sel) sel--;
		if (k == 2 && sel < ne - 1) sel++;
		if (k == ' ') { sel += ROWS; if (sel >= ne) sel = ne - 1; }
		if (sel < top) { top = sel > ROWS - 1 ? sel - ROWS + 1 : 0; full = 1; }
		else if (sel >= top + ROWS) { top = sel; full = 1; }
		else if (sel != old) { line(old, top, 0); line(sel, top, 1); }
		if (k == 13 && E[sel].dir) { if (load(E[sel].lba, E[sel].len)) { at(22, 1); err(1); wait_key(); return; } top = sel = 0; full = 1; }
		if (k == 'C' && !E[sel].dir) copy(sel);
	}
}

void start_c(void) {
	u32 *p, sum = 0, t, max, blocks, rl, rs; long r; int i, j, k, ok;
	gemdos1(0x20, 0);                               /* supervisor */
	buf = (u8 *)gemdos1(0x48, 32768 + 16 + (long)sizeof(Ent) * MAXE);
	if (!buf) { puts_("Out of memory."); goto fin; }
	E = (Ent *)(buf + 32768 + 16); buf = (u8 *)(((u32)buf + 15) & ~15UL);
	head("");
	at(3, 1); puts_("EmuTOS SCSI interface   : ");
	for (p = (u32 *)peek(0x5A0), root = 0; p && p[0]; p += 2) if (p[0] == 0x53435349UL) root = (u8 *)p[1];
	if (!root) { puts_(REV " NOT FOUND " NOR); at(5, 1); puts_("Boot EmuTOS 1.4 or later (TOS 4.04 does not have it)."); goto fin; }
	puts_("version "); hex(*(u16 *)root, 4);
	at(4, 1); puts_("Drive ID 2              : ");
	rescan(1);
	r = open_(1, &max); if (r < 0) { puts_("no answer"); at(6, 1); puts_("Mount the .ISO in the OSD (Floppy B / CD) and try again."); goto fin; }
	handle = (u32)r;
	cl(); cdb[0] = 0x12; cdb[4] = 36; for (i = 0; i < 36; i++) buf[i] = 0;
	r = in_(6, buf, 36); if (r) { err(r); goto fin2; }
	txt(buf + 8, 24); puts_((buf[0] & 31) == 5 ? "  (CD-ROM)" : "  (NOT a CD)");
	at(5, 1); puts_("Disc                    : ");
	cl(); cdb[0] = 0x25; r = in_(10, buf, 8);
	if (r) { err(r); at(7, 1); puts_("Mount the .ISO in the OSD: Floppy B / CD"); goto fin2; }
	blocks = be(buf) + 1; dec(blocks); puts_(" blocks of "); dec(be(buf + 4)); puts_(" = "); dec(blocks / 512); puts_(" MB");
	at(6, 1); puts_("Volume                  : ");
	r = readb(16, 1, buf); if (r) { err(r); goto fin2; }
	if (buf[1] != 'C' || buf[2] != 'D' || buf[3] != '0') { puts_(REV " NOT ISO 9660 " NOR); goto fin2; }
	txt(buf + 40, 32); rl = be(buf + 156 + 6); rs = be(buf + 156 + 14);
	ok = buf[40] == 'S' && buf[41] == 'I' && buf[42] == 'L' && buf[43] == 'V' && blocks > 156000 && blocks < 157000;
	at(7, 1); puts_("2 MB read               : ");
	t = hz();
	for (i = 0; i < 64; i++) {
		r = readb(16 + i * 16, 16, buf); if (r) { err(r); goto fin2; }
		for (j = 0, p = (u32 *)buf; j < 8192; j++) sum = (sum << 1 | sum >> 31) + *p++;
	}
	t = hz() - t; if (!t) t = 1;
	dec(2048UL * 200 / t); puts_(" KB/s, checksum $"); hex(sum, 8);
	at(8, 1); puts_("Data                    : ");
	if (!ok) puts_("no reference (only for the TOS Silver 2000 disc)");
	else if (sum == REFSUM) puts_("the 2 MB are identical to the original"); else puts_("DIFFERENT from the original");
	at(10, 1);
	if (ok && sum == REFSUM) puts_(REV " CDTEST: ALL PASS " NOR); else if (ok) puts_(REV " ERRORS FOUND " NOR); else puts_(REV " CD READS OK " NOR);
	at(12, 1); puts_("E = browse the CD     any other key = quit");
	k = key(); if (k == 'E') browse(rl, rs);
	call1(30, handle); puts_("\033E\033e"); return;
fin2:
	call1(30, handle);
fin:
	wait_key(); puts_("\033E\033e");
}
