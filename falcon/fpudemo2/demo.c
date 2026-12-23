/* FPUDEMO 2 - the Falcon's 68882 (QM10CL120 + Lyra) against software floating point.
   The same surface twice, same source (row.c): left without FPU (softmath.c), right with the
   68882's FSQRT, FSIN and FETOX. Only the computation is timed (_hz_200). GPL v2 or later. */
static long gemdos1(short f, long a) { register long r __asm__("d0");
	__asm__ volatile("move.l %1,-(%%sp); move.w %2,-(%%sp); trap #1; addq.l #6,%%sp" : "=r"(r) : "r"(a), "r"(f) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long gemdos0(short f) { register long r __asm__("d0");
	__asm__ volatile("move.w %1,-(%%sp); trap #1; addq.l #2,%%sp" : "=r"(r) : "r"(f) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long super_(long s) { register long r __asm__("d0");
	__asm__ volatile("move.l %1,-(%%sp); move.w #0x20,-(%%sp); trap #1; addq.l #6,%%sp" : "=r"(r) : "r"(s) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static void puts_(const char *s) { gemdos1(9, (long)s); }
static void dec(long v) { char b[12]; int i = 11; b[i] = 0; if (v < 0) v = -v; do { b[--i] = '0' + v % 10; v /= 10; } while (v); puts_(b + i); }
static void hex8(unsigned long v) { char b[9]; for (int i = 7; i >= 0; i--) { b[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; } b[8] = 0; puts_(b); }
static void secs(long ticks) { dec(ticks / 200); puts_("."); long c = (ticks % 200) / 2; if (c < 10) puts_("0"); dec(c); puts_(" s"); }
static void at(int row, int col) { char b[5] = { 27, 'Y', (char)(32 + row), (char)(32 + col), 0 }; puts_(b); }

/* Line-A */
static short *la;
static void la_init(void) { register long a0 __asm__("a0"); __asm__ volatile(".word 0xA000" : "=r"(a0) : : "d0","d1","d2","a1","a2","memory","cc"); la = (short *)a0; }
static void plot(int x, int y, int c) {
	short *intin = *(short **)((char *)la + 8), *ptsin = *(short **)((char *)la + 12);
	intin[0] = c; ptsin[0] = x; ptsin[1] = y;
	__asm__ volatile(".word 0xA001" : : : "d0","d1","d2","a0","a1","a2","memory","cc");
}
static long hz200(void) { long s = super_(0); long t = *(volatile long *)0x4BA; super_(s); return t; }
static unsigned long cookie(unsigned long id) {
	long s = super_(0); unsigned long *p = *(unsigned long **)0x5A0, v = 0;
	if (p) for (; p[0]; p += 2) if (p[0] == id) { v = p[1]; break; }
	super_(s); return v;
}


#define W0 300
#define D0 128
void row_soft(int j, int w, int d, short *out);
void row_fpu(int j, int w, int d, short *out);
static short (*zc)[W0], zf[W0];
static short ymin[W0];
static long pal[64], oldpal[64];
static int W, X0, Y0, half, planes, first, nh;

static long rgbpal(short op, short idx, short n, long *p) { register long r __asm__("d0");
	__asm__ volatile("move.l %4,-(%%sp); move.w %3,-(%%sp); move.w %2,-(%%sp); move.w %1,-(%%sp); trap #14; lea 10(%%sp),%%sp"
		: "=r"(r) : "r"(op), "r"(idx), "r"(n), "r"(p) : "d1","d2","a0","a1","a2","memory","cc"); return r; }

static int key(void) { register long r __asm__("d0");
	__asm__ volatile("move.w #0xFF,-(%%sp); move.w #6,-(%%sp); trap #1; addq.l #4,%%sp" : "=r"(r) : : "d1","d2","a0","a1","a2","memory","cc"); return (int)(r & 0xFF); }

/* blue - cyan - green - yellow - red - white; the grid at half brightness */
static void make_pal(void) {
	static const unsigned char k[7][3] = { {20,20,110}, {20,90,220}, {0,200,210}, {30,190,60}, {240,220,40}, {235,60,30}, {255,255,255} };
	for (int g = 0; g < 2; g++) for (int i = 0; i < nh; i++) {
		int t = i * 6 * 64 / (nh - 1), a = t >> 6, f = t & 63; if (a > 5) { a = 5; f = 64; }
		long v = 0;
		for (int c = 0; c < 3; c++) { int x = k[a][c] + (k[a + 1][c] - k[a][c]) * f / 64; if (g) x = x * 9 / 16; v = v << 8 | x; }
		pal[g * nh + i] = v;
	}
}
static int colour(int z, int grid) {
	int h = (z + 620) * nh / 1500; if (h < 0) h = 0; if (h >= nh) h = nh - 1;
	int n = h + (grid ? nh : 0);
	if (planes <= 8) return first + n;
	long v = pal[n]; return (int)((v >> 8 & 0xF800) | (v >> 5 & 0x07E0) | (v >> 3 & 0x1F));
}
/* one row of the surface, front to back: only the visible part is drawn */
static void draw_row(int x0, int j, const short *z) {
	int base = Y0 + ((62 + D0 - 1 - j) >> half);
	if (j == 0) for (int i = 0; i < W; i++) ymin[i] = base + (16 >> half);
	for (int i = 0; i < W; i++) {
		int sy = base - ((z[i] * 70) >> (10 + half)), y = ymin[i];
		if (sy >= y) continue;
		int c = colour(z[i], j == 0 || i % 15 == 0 || i == W - 1 || j % 8 == 0);
		while (y > sy) plot(x0 + i, --y, c);
		ymin[i] = sy;
	}
}

void start_c(void) {
	puts_("\033E\033f");
	la_init();
	int sw = la[-12 / 2], sh = la[-4 / 2]; planes = la[0];
	int line = sh >= 400 ? 16 : 8;
	half = sh < 400; X0 = 8; Y0 = 4;
	W = (sw - 24) / 2; if (W > W0) W = W0;
	nh = planes >= 8 ? 32 : 6; first = planes >= 8 ? 64 : 1;
	unsigned long fpu = cookie(0x5F465055), cpu = cookie(0x5F435055);
	if (planes < 4) { puts_("FPUDEMO needs 16 colours or more.\r\nPress a key."); gemdos0(7); return; }
	zc = (short (*)[W0])gemdos1(72, (long)D0 * W0 * 2);
	if ((long)zc <= 0) { puts_("Out of memory."); gemdos0(7); return; }
	make_pal();
	if (planes <= 8) { rgbpal(94, first, nh * 2, oldpal); rgbpal(93, first, nh * 2, pal); }

	at((Y0 + (212 >> half)) / line + 1, 0);
	puts_(" FPUDEMO 2   Falcon030 QM10CL120 v7.F   _CPU="); dec(cpu); puts_("  _FPU=$"); hex8(fpu);
	puts_("\r\n z = sin(r) * e^(-r/8),  r = sqrt(x2 + y2).   Double precision, ");
	dec((long)W * D0); puts_(" points.\r\n Left: no FPU (software).   Right: with the 68882.   ESC = quit\r\n");

	long t0, ts = 0, tf = 0, np = (long)W * D0, dif = 0;
	for (int j = 0; j < D0; j++) {
		t0 = hz200(); row_soft(j, W, D0, zc[j]); ts += hz200() - t0;
		draw_row(X0, j, zc[j]);
		if (key() == 27) goto end;
	}
	puts_("\r\n No FPU     : "); secs(ts); puts_("   "); dec(ts * 5000 / np); puts_(" us per point");
	if ((fpu >> 16) == 0) { puts_("\r\n No FPU (_FPU cookie = 0): wait for the Lyra and do a Cold Reset."); goto wait; }
	for (int j = 0; j < D0; j++) {
		t0 = hz200(); row_fpu(j, W, D0, zf); tf += hz200() - t0;
		draw_row(X0 + W + 8, j, zf);
		for (int i = 0; i < W; i++) if (zf[i] != zc[j][i]) dif++;
		if (key() == 27) goto end;
	}
	puts_("\r\n With 68882 : "); secs(tf); puts_("   "); dec(tf * 5000 / np); puts_(" us per point");
	if (tf > 0 && ts > 0) {
		int wins = ts >= tf; long q = wins ? ts * 10 / tf : tf * 10 / ts;
		puts_("\r\n 68882 "); dec(q / 10); puts_("."); dec(q % 10); puts_(wins ? " times faster.   " : " times SLOWER.   ");
	}
	puts_("Different points: "); dec(dif); puts_("\r\n (Only the computation is timed, not the drawing)");
wait:
	puts_("   Press a key.");
	gemdos0(7);
end:
	if (planes <= 8) rgbpal(93, first, nh * 2, oldpal);
	puts_("\033e\033E");
}
