/* MIDITEST - MIDI test for the Falcon030 (QM10CL120 v7.F). Everything goes through the BIOS (device 3, ACIA $FFFC04).
   GPL v2 or later. */
static long gemdos1(short f, long a) { register long r __asm__("d0");
	__asm__ volatile("move.l %1,-(%%sp); move.w %2,-(%%sp); trap #1; addq.l #6,%%sp" : "=r"(r) : "r"(a), "r"(f) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static long bios1(short f, short d) { register long r __asm__("d0");
	__asm__ volatile("move.w %1,-(%%sp); move.w %2,-(%%sp); trap #13; addq.l #4,%%sp" : "=r"(r) : "r"(d), "r"(f) : "d1","d2","a0","a1","a2","memory","cc"); return r; }
static void bconout(short d, short c) { __asm__ volatile("move.w %0,-(%%sp); move.w %1,-(%%sp); move.w #3,-(%%sp); trap #13; addq.l #6,%%sp" : : "r"(c), "r"(d) : "d0","d1","d2","a0","a1","a2","memory","cc"); }
static int key(void) { register long r __asm__("d0");
	__asm__ volatile("move.w #0xFF,-(%%sp); move.w #6,-(%%sp); trap #1; addq.l #4,%%sp" : "=r"(r) : : "d1","d2","a0","a1","a2","memory","cc"); return (int)(r & 0xFF); }
static void puts_(const char *s) { gemdos1(9, (long)s); }
static void dec(long v) { char b[12]; int i = 11; b[i] = 0; if (v < 0) v = -v; do { b[--i] = '0' + v % 10; v /= 10; } while (v); puts_(b + i); }
static void hex2(int v) { char b[4]; b[0] = "0123456789ABCDEF"[v >> 4 & 15]; b[1] = "0123456789ABCDEF"[v & 15]; b[2] = ' '; b[3] = 0; puts_(b); }
static void at(int row, int col) { char b[5]; b[0] = 27; b[1] = 'Y'; b[2] = (char)(32 + row); b[3] = (char)(32 + col); b[4] = 0; puts_(b); }
static long hz200(void) { long s, t; volatile long *p; __asm__("" : "=a"(p) : "0"(0x4BA)); s = gemdos1(0x20, 0); t = *p; gemdos1(0x20, s); return t; }

#define REV "\033p"
#define NOR "\033q"
#define MIN_N 36
#define MAX_N 96

static long sent;
static void m(int v) { bconout(3, (short)(v & 0xFF)); sent++; }
static void m2(int a, int b) { m(a); m(b); }
static void m3(int a, int b, int c) { m(a); m(b); m(c); }
static int row_of[16];

static void mark(int ch, int n, int on) {
	if (!row_of[ch] || n < MIN_N || n > MAX_N) return;
	at(row_of[ch], 15 + n - MIN_N);
	if (on) puts_(REV " " NOR);
	else { char b[2]; b[0] = (0x54A >> (n % 12) & 1) ? '\'' : (n % 12 ? '.' : '|'); b[1] = 0; puts_(b); }
}
static void on(int ch, int n, int v) { m3(0x90 | ch, n, v); mark(ch, n, 1); }
static void off(int ch, int n) { m3(0x80 | ch, n, 64); mark(ch, n, 0); }
static void prog(int ch, int p, int vol, int pan) { m3(0xB0 | ch, 121, 0); m2(0xC0 | ch, p); m3(0xB0 | ch, 7, vol); m3(0xB0 | ch, 10, pan); }
static void quiet(void) { int c; for (c = 0; c < 16; c++) m3(0xB0 | c, 123, 0); }
static void strip(int row, int ch, const char *name) {
	int n; at(row, 1); puts_(name); row_of[ch] = row;
	for (n = MIN_N; n <= MAX_N; n++) mark(ch, n, 0);
}
static int wait_to(long t) { int k = 0; do { int c = key(); if (c) k = c; } while (hz200() - t < 0 && k != 27); return k; }
static void clear_strips(void) { int i; for (i = 0; i < 16; i++) row_of[i] = 0; }

/* Ode to Joy (Beethoven, 9th symphony): note and length in eighths */
static const unsigned char A1[] = { 64,2,64,2,65,2,67,2, 67,2,65,2,64,2,62,2, 60,2,60,2,62,2,64,2, 64,3,62,1,62,4, 0 };
static const unsigned char A2[] = { 64,2,64,2,65,2,67,2, 67,2,65,2,64,2,62,2, 60,2,60,2,62,2,64,2, 62,3,60,1,60,4, 0 };
static const unsigned char B1[] = { 62,2,62,2,64,2,60,2, 62,2,64,1,65,1,64,2,60,2, 62,2,64,1,65,1,64,2,62,2, 60,2,62,2,55,4, 0 };
/* chords, two per bar: C G F Am Dm E7 */
static const char CA1[] = "CCGGCCGG", CA2[] = "CCGGCCGC", CB1[] = "GCGCGEAG";
static const unsigned char TRI[7][4] = { {'C',60,64,67}, {'G',59,62,67}, {'F',60,65,69}, {'A',60,64,69}, {'D',62,65,69}, {'E',59,64,68}, {0,60,64,67} };
static const unsigned char BAS[7][2] = { {48,43}, {43,50}, {41,48}, {45,40}, {50,45}, {40,47}, {48,43} };

static int play_part(const unsigned char *p, const char *ch, int full, long *t) {
	int step = 0, left = 0, note = 0, tri = -1, bass = 0, drum = 0, i, k = 0;
	while (1) {
		if (!left) {
			if (note) off(0, note + 12 * (full > 1));
			if (!*p) break;
			note = *p++; left = *p++;
			on(0, note + 12 * (full > 1), 104);
		}
		if (!(step & 3)) {
			if (tri >= 0) for (i = 1; i < 4; i++) off(2, TRI[tri][i]);
			for (tri = 0; TRI[tri][0] && TRI[tri][0] != (unsigned char)ch[step >> 2]; tri++) ;
			for (i = 1; i < 4; i++) on(2, TRI[tri][i], 70);
		}
		if (full && !(step & 1)) {
			if (bass) off(1, bass);
			bass = BAS[tri][step >> 1 & 1]; on(1, bass, 100);
		}
		if (full) {
			if (drum) off(9, drum);
			drum = (step & 7) == 0 || (step & 7) == 4 ? 36 : (step & 3) == 2 ? 38 : 42;
			on(9, drum, drum == 42 ? 60 : 100);
		}
		*t += 46; step++; left--;
		at(20, 1); puts_("Bytes sent: "); dec(sent); puts_("   ");
		if (wait_to(*t) == 27) { k = 27; break; }
	}
	if (k && note) off(0, note + 12 * (full > 1));
	if (tri >= 0) for (i = 1; i < 4; i++) off(2, TRI[tri][i]);
	if (bass) off(1, bass);
	if (drum) off(9, drum);
	return k;
}

static void head(const char *s) {
	puts_("\033E\033f" REV " MIDITEST " NOR "  Falcon030 QM10CL120 v7.F   MIDI through the ACIA $FFFC04, 31250 baud");
	at(2, 1); puts_(s); clear_strips(); sent = 0;
}
static void melody(void) {
	long t; int k;
	head("Melody: Ode to Joy (Beethoven)      ESC = stop");
	at(3, 1); puts_("To hear it on the board: OSD > MIDI = Internal (or Both)");
	strip(6, 0, "1  Piano"); strip(8, 2, "3  Strings"); strip(10, 1, "2  Bass"); strip(12, 9, "10 Drums");
	prog(0, 0, 112, 64); prog(1, 33, 100, 56); prog(2, 48, 78, 80); m3(0xB9, 7, 100);
	t = hz200() + 20;
	k = play_part(A1, CA1, 0, &t);
	if (!k) k = play_part(A2, CA2, 1, &t);
	if (!k) { at(6, 1); puts_("1  Trumpet  "); m2(0xC0, 56); k = play_part(B1, CB1, 1, &t); }
	if (!k) { at(6, 1); puts_("1  Flute    "); m2(0xC0, 73); k = play_part(A2, CA2, 2, &t); }
	if (!k) { on(9, 49, 100); on(0, 72, 100); on(1, 36, 110); for (k = 0; k < 3; k++) on(2, 60 + "\0\4\7"[k], 80);
		wait_to(t + 300); off(9, 49); off(0, 72); off(1, 36); for (k = 0; k < 3; k++) off(2, 60 + "\0\4\7"[k]); }
	quiet();
	at(20, 1); puts_("Bytes sent: "); dec(sent); puts_("   End.");
}

static void instruments(void) {
	static const struct { unsigned char p; const char n[18]; } T[] = { {0,"Piano"}, {11,"Vibraphone"}, {19,"Church organ"}, {24,"Guitar"}, {40,"Violin"}, {48,"Strings"}, {56,"Trumpet"}, {65,"Alto sax"}, {73,"Flute"}, {80,"Square wave"} };
	static const unsigned char ar[] = { 60, 64, 67, 72, 67, 64, 60 };
	int i, j; long t;
	head("General MIDI instruments      ESC = stop"); strip(16, 0, "Keyboard");
	t = hz200() + 10;
	for (i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
		at(4 + i, 3); puts_(REV); dec(T[i].p + 1); puts_("  "); puts_(T[i].n); puts_(NOR);
		prog(0, T[i].p, 110, 64);
		for (j = 0; j < 7; j++) { on(0, ar[j], 100); t += j == 6 ? 80 : 36; int k = wait_to(t); off(0, ar[j]); if (k == 27) { quiet(); return; } }
		at(4 + i, 3); dec(T[i].p + 1); puts_("  "); puts_(T[i].n);
	}
	quiet(); at(20, 1); puts_("Bytes sent: "); dec(sent); puts_("   End.");
}

#define NLOOP 4096
static unsigned char tx[256];
static int avail(void) { return bios1(1, 3) != 0; }
static int get(void) { return (int)(bios1(2, 3) & 0xFF); }
static void loop(void) {
	long s = 0, r = 0, bad = 0, t0, t1, last; unsigned long rnd = 0x1234567; int first = -1, c;
	head("Loop test: 4096 bytes through MIDI OUT that must come back through MIDI IN");
	at(4, 1); puts_("OSD > MIDI = Loop test  (inside the FPGA)");
	at(5, 1); puts_("OSD > MIDI = Jacks      (with a cable from J19 to J20)");
	while (avail()) get();
	t0 = last = t1 = hz200();
	while (r < NLOOP) {
		if (s < NLOOP && s - r < 64) { rnd = rnd * 1103515245UL + 12345; c = (int)(rnd >> 16 & 0xFF); tx[s & 255] = (unsigned char)c; bconout(3, (short)c); s++; }
		while (avail() && r < s) { c = get(); if (c != tx[r & 255]) { bad++; if (first < 0) first = (int)r; } r++; if (r == NLOOP) t1 = hz200(); last = 0; }
		if (!last) last = hz200(); else if (s - r >= 64 || s == NLOOP) { if (hz200() - last > 100) break; }
	}
	at(8, 1); puts_("Sent         : "); dec(s);
	at(9, 1); puts_("Received     : "); dec(r);
	at(10, 1); puts_("Different    : "); dec(bad); if (first >= 0) { puts_("  (first one at "); dec(first); puts_(")"); }
	if (r == NLOOP) { long d = t1 - t0; if (d < 1) d = 1; at(11, 1); puts_("Speed        : "); dec((long)NLOOP * 200 / d); puts_(" bytes/s   (theory: 3125)"); }
	at(13, 1);
	if (r == NLOOP && !bad) puts_(REV " MIDITEST: ALL PASS " NOR);
	else if (!r) puts_(REV " NOTHING COMES BACK " NOR "  Check the OSD MIDI option or the cable");
	else puts_(REV " ERRORS FOUND " NOR);
}

static void monitor(void) {
	long n = 0; int col = 0, row = 5, c;
	head("MIDI IN monitor: play something on the device connected to J20      ESC = quit");
	at(3, 1); puts_("Received : 0");
	while (key() != 27) while (avail()) {
		c = get(); if (c >= 0xF8) continue;             /* clock and active sensing */
		if (c & 0x80 && col > 18) { col = 0; if (++row > 19) row = 5; at(row, 1); puts_("\033K"); }
		at(row, 1 + col * 3); hex2(c); if (++col > 24) { col = 0; if (++row > 19) row = 5; at(row, 1); puts_("\033K"); }
		n++; at(3, 12); dec(n);
	}
}

void start_c(void) {
	int k, wait = 0;
	puts_("\033w");
	while (1) {
		if (wait) { at(22, 1); puts_("Press a key."); while (!key()) ; }
		head("");
		at(4, 3); puts_("1  Play the melody            (OSD > MIDI = Internal)");
		at(6, 3); puts_("2  Loop test                  (OSD > MIDI = Loop test, or Jacks with a cable)");
		at(8, 3); puts_("3  Hear the instruments       (OSD > MIDI = Internal)");
		at(10, 3); puts_("4  MIDI IN monitor            (OSD > MIDI = Jacks)");
		at(13, 3); puts_("ESC  Quit");
		while (!(k = key())) ;
		wait = 1;
		if (k == '1') melody(); else if (k == '2') loop(); else if (k == '3') instruments(); else { wait = 0; if (k == '4') monitor(); else if (k == 27) break; }
	}
	quiet(); puts_("\033E\033e\033v");
}
