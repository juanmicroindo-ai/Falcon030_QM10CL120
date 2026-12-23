/* CDSCSI.BOS - SCSI CD-ROM driver for BetaDOS/MetaDOS on top of the SCSIDRV interface ('SCSI' cookie, EmuTOS 1.3 or later).
   BDCONFIG.SYS:  *BOS, c:\auto\cdscsi.bos, A:2     (the number is the SCSI ID)
   GPL v2 or later. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
typedef struct { u32 handle; const u8 *cdb; u16 len; void *buf; u32 n; u8 *sense; u32 tout; u16 flags; } Cmd;
typedef struct { void *next; u32 attr; u16 letter, dma, sub; void **func; u16 status; u32 res[2]; char name[32]; } Hdr;
#define EDRVNR (-2L)
#define E_CHNG (-14L)
extern void f_open(void), f_close(void), f_read(void), f_write(void), f_seek(void), f_status(void), f_ioctl(void), f_none(void);
const char name[32] = "CD-ROM SCSI (SCSIDRV)";
static void *func[16];
static Hdr hdr;
static u8 *root;
static u32 handle, id[2], sum;
static u8 chg, sense[18], cdb[10], sec[2048 + 16];

static u32 peek(u32 a) { volatile u32 *p; __asm__("" : "=a"(p) : "0"(a)); return *p; }
static void msg(const char *s) { __asm__ volatile("move.l %0,-(%%sp); move.w #9,-(%%sp); trap #1; addq.l #6,%%sp" : : "r"(s) : "d0","d1","d2","a0","a1","a2","memory","cc"); }
static long s_in(Cmd *c) { register long r __asm__("d0"); void *f = *(void **)(root + 2);
	__asm__ volatile("move.l %1,-(%%sp); jsr (%2); addq.l #4,%%sp" : "=r"(r) : "d"(c), "a"(f) : "d1","d2","a0","a1","memory","cc"); return r; }
static void s_rescan(void) { void *f = *(void **)(root + 22);
	__asm__ volatile("move.w #1,-(%%sp); jsr (%0); addq.l #2,%%sp" : : "a"(f) : "d0","d1","d2","a0","a1","memory","cc"); }
static long s_open(void) { register long r __asm__("d0"); u32 max; void *f = *(void **)(root + 26);
	__asm__ volatile("move.l %1,-(%%sp); move.l %2,-(%%sp); move.w #1,-(%%sp); jsr (%3); lea 10(%%sp),%%sp" : "=r"(r) : "d"(&max), "d"(id), "a"(f) : "d1","d2","a0","a1","memory","cc"); return r; }
static u8 *own(void) { return (u8 *)(((u32)sec + 15) & ~15UL); }

static long rd(u32 lba, u32 n, void *b)
{
	Cmd c; long r = 0; int i;
	if (!handle) {
		r = s_open();
		if (r < 0) { s_rescan(); r = s_open(); }
		if (r < 0) return EDRVNR;
		handle = (u32)r;
	}
	for (i = 0; i < 3; i++) {
		cdb[0] = 0x28; cdb[1] = 0; cdb[2] = (u8)(lba >> 24); cdb[3] = (u8)(lba >> 16); cdb[4] = (u8)(lba >> 8); cdb[5] = (u8)lba;
		cdb[6] = 0; cdb[7] = (u8)(n >> 8); cdb[8] = (u8)n; cdb[9] = 0;
		c.handle = handle; c.cdb = cdb; c.len = 10; c.buf = b; c.n = n << 11; c.sense = sense; c.tout = 2000; c.flags = 0;
		r = s_in(&c);
		if (!r) return 0;
		if (r == 2 && (sense[2] & 15) == 6) chg = 1;                /* unit attention */
		if (r == 2 && (sense[2] & 15) == 2) return EDRVNR;
	}
	return -11;                                                     /* EREADF */
}

long bos_read(u8 *b, u32 lba, u32 n)
{
	long r;
	if (lba > 16 && chg) return E_CHNG;
	if (((u32)b & 1) || (u32)b >= 0xE00000UL) {                     /* outside ST-RAM or odd address: block by block */
		for (; n; n--, lba++) {
			u32 *s = (u32 *)own(); int i;
			r = rd(lba, 1, s); if (r) return r;
			for (i = 0; i < 2048; i++) *b++ = ((u8 *)s)[i];
		}
	} else for (; n; ) {
		u32 k = n > 64 ? 64 : n;
		r = rd(lba, k, b); if (r) return r;
		lba += k; b += k << 11; n -= k;
	}
	if (lba > 16) chg = 0;
	return 0;
}

/* The core does not report an image change: the volume descriptor is compared. Bit 3 = disc changed. */
long bos_status(u8 *ext)
{
	u32 s = 0, *p = (u32 *)own(); int i; long r = rd(16, 1, p);
	if (ext) for (i = 0; i < 32; i++) ext[i] = 0;
	if (r) { sum = 0; chg = 1; return r; }
	for (i = 0; i < 512; i++) s = (s << 1 | s >> 31) + *p++;
	if (s != sum) chg = 1;
	sum = s;
	return chg ? 8 : 0;
}

long bos_init(u32 letter, u32 chan)
{
	u32 *p; int i;
	for (p = (u32 *)peek(0x5A0), root = 0; p && p[0]; p += 2) if (p[0] == 0x53435349UL) root = (u8 *)p[1];
	if (!root) { msg("CDSCSI.BOS: EmuTOS 1.3 or later is needed (SCSIDRV)\r\n"); return -15; }
	id[0] = 0; id[1] = chan & 7; handle = 0; sum = 0; chg = 1;
	for (i = 0; i < 16; i++) func[i] = (void *)f_none;
	func[0] = func[8] = func[9] = func[10] = (void *)0xFFFFFFFFUL;
	func[1] = (void *)f_open; func[2] = (void *)f_close; func[3] = (void *)f_read; func[4] = (void *)f_write;
	func[5] = (void *)f_seek; func[6] = (void *)f_status; func[7] = (void *)f_ioctl;
	hdr.next = 0; hdr.attr = 0; hdr.letter = (u16)letter; hdr.dma = (u16)chan; hdr.sub = 0; hdr.func = func; hdr.status = 0; hdr.res[0] = hdr.res[1] = 0;
	for (i = 0; i < 32; i++) hdr.name[i] = name[i];
	return (long)&hdr;
}
