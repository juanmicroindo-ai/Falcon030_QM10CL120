/*
 * lyra_gpio.h - PiLink link over the ARM bus of the v7.F board (Luckfox Lyra RK3506G2 in U1)
 *
 *   ARM_D0  GPIO1_B1 (gpio1 9)   ARM_D1  GPIO1_B2 (gpio1 10)
 *   ARM_D2..D15  gpio0 lines 12 13 0 1 11 10 9 8 7 6 5 4 3 2
 *   REQ GPIO1_C2 (18, out)  WR GPIO1_D1 (25, out)  CLK GPIO1_B3 (11, out, fixed at 0)
 *   ACK GPIO1_C3 (19, in)   IRQ GPIO1_D2 (26, in)  READY GPIO1_D3 (27, in)
 *
 * The chardev (uAPI v2) reserves the lines and sets the pinmux; data and direction go through /dev/mem to
 * the Rockchip GPIO v2 registers (base from /sys/bus/gpio/devices/gpiochipN): DR_L 00 DR_H 04 DDR_L 08
 * DDR_H 0C (bits 31:16 = write mask), EXT_PORT 70. --lento: everything through the chardev.
 * Reads: ACK, D0 and D1 in the same gpio1 EXT; D2-D15 in the gpio0 EXT right after (the FPGA leaves D
 * stable 3 cycles before ACK). --relee: read the gpio1 EXT again after ACK.
 */
#ifndef LYRA_GPIO_H
#define LYRA_GPIO_H

#include <linux/gpio.h>
#include <sys/ioctl.h>

#define L_REQ 18u
#define L_WR  25u
#define L_CLK 11u
#define L_ACK 19u
#define B_IRQ (1u << 26)                          /* LEV() format: gpio1 EXT */
#define B_RDY (1u << 27)
#define G1_D  (3u << 9)                           /* ARM_D0/D1 in gpio1 DR_L */
#define G0_D  0x3FFFu                             /* ARM_D2..D15 in gpio0 DR_L */
#define ACK_TMO 5000000u                          /* EXT reads (~0.5-1 s) */
enum { R_DRL = 0, R_DRH = 1, R_DDRL = 2, R_DDRH = 3, R_EXT = 0x70 / 4 };

#ifdef LYRA_FAKE
uint32_t fake_rd(volatile uint32_t *b, unsigned i);
void fake_wr(volatile uint32_t *b, unsigned i, uint32_t v);
void lyra_fake_init(volatile uint32_t **p0, volatile uint32_t **p1);
#define RD(b, i)    fake_rd((b), (i))
#define WR(b, i, v) fake_wr((b), (i), (v))
#else
#define RD(b, i)    ((b)[i])
#define WR(b, i, v) ((b)[i] = (v))
#endif

static const unsigned ly_d0[14] = { 12, 13, 0, 1, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2 };
static const unsigned ly_d1[2]  = { 9, 10 };
static const unsigned ly_o[3]   = { L_REQ, L_WR, L_CLK };
static const unsigned ly_i[3]   = { L_ACK, 26, 27 };
enum { O_REQ = 0, O_WR = 1, O_CLK = 2 };

static volatile uint32_t *g0, *g1;
static uint32_t w0lo[256], w0hi[256];             /* byte of D -> gpio0 bits */
static uint16_t r0lo[128], r0hi[128];             /* gpio0 EXT bits 0-6 / 7-13 -> D */
static uint32_t d0_sh, d1_sh;                     /* last value written to DR_L (D bits only) */
static int ly_lento, ly_relee, ly_ok;
static int fd_d0 = -1, fd_d1 = -1, fd_o = -1, fd_i = -1;
static uint32_t ovals;

static void ly_tables(void)
{
    memset(w0lo, 0, sizeof w0lo); memset(w0hi, 0, sizeof w0hi);
    for (int v = 0; v < 256; v++)
        for (int b = 0; b < 8; b++) if (v >> b & 1) {
            if (b >= 2) w0lo[v] |= 1u << ly_d0[b - 2];
            w0hi[v] |= 1u << ly_d0[b + 6];
        }
    for (int v = 0; v < 128; v++) {
        uint16_t lo = 0, hi = 0;
        for (int i = 0; i < 14; i++) {
            if (ly_d0[i] < 7 && (v >> ly_d0[i] & 1)) lo |= (uint16_t)(1u << (i + 2));
            if (ly_d0[i] >= 7 && (v >> (ly_d0[i] - 7) & 1)) hi |= (uint16_t)(1u << (i + 2));
        }
        r0lo[v] = lo; r0hi[v] = hi;
    }
}

/* ------------------------------------------------------------ chardev (reservation, pinmux, --lento) */
static int ly_chip(const char *want, int fallback)
{
    char path[32];
    for (int n = 0; n < 16; n++) {
        snprintf(path, sizeof path, "/dev/gpiochip%d", n);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        struct gpiochip_info ci;
        memset(&ci, 0, sizeof ci);
        if (!ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &ci) &&
            (!strcmp(ci.label, want) || !strcmp(ci.name, want) || strstr(ci.label, want))) return fd;
        close(fd);
    }
    snprintf(path, sizeof path, "/dev/gpiochip%d", fallback);
    return open(path, O_RDWR | O_CLOEXEC);
}

static int ly_request(int chip, const unsigned *lines, unsigned n, uint64_t flags, uint64_t vals, const char *who)
{
    struct gpio_v2_line_request r;
    memset(&r, 0, sizeof r);
    for (unsigned i = 0; i < n; i++) r.offsets[i] = lines[i];
    r.num_lines = n;
    strncpy(r.consumer, "lyra68k", sizeof r.consumer - 1);
    r.config.flags = flags;
    if (flags & GPIO_V2_LINE_FLAG_OUTPUT) {
        r.config.num_attrs = 1;
        r.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        r.config.attrs[0].attr.values = vals;
        r.config.attrs[0].mask = (1ull << n) - 1;
    }
    if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &r) < 0) {
        fprintf(stderr, "No se pueden pedir las lineas de %s: %s (ocupadas? lyralink u otro lyra68k_emu en marcha)\n", who, strerror(errno));
        return -1;
    }
    return r.fd;
}

static uint64_t cd_get(int fd, unsigned n)
{
    struct gpio_v2_line_values v = { 0, (1ull << n) - 1 };
    if (ioctl(fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) < 0) return 0;
    return v.bits;
}

static void cd_set(int fd, uint64_t mask, uint64_t bits)
{
    struct gpio_v2_line_values v = { bits, mask };
    (void)ioctl(fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v);
}

static void cd_dir(int fd, unsigned n, int out, uint64_t vals)
{
    struct gpio_v2_line_config c;
    memset(&c, 0, sizeof c);
    c.flags = out ? GPIO_V2_LINE_FLAG_OUTPUT : GPIO_V2_LINE_FLAG_INPUT;
    if (out) {
        c.num_attrs = 1;
        c.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        c.attrs[0].attr.values = vals;
        c.attrs[0].mask = (1ull << n) - 1;
    }
    (void)ioctl(fd, GPIO_V2_LINE_SET_CONFIG_IOCTL, &c);
}

static void cd_out(unsigned bit, int on)
{
    if (on) ovals |= 1u << bit; else ovals &= ~(1u << bit);
    cd_set(fd_o, 1u << bit, ovals);
}

static void cd_bus_out(uint32_t v)
{
    if (dir_out) { cd_set(fd_d1, 3, v & 3u); cd_set(fd_d0, 0x3FFF, (v >> 2) & 0x3FFFu); return; }
    if (!wr_hi) { cd_out(O_WR, 1); wr_hi = 1; }
    (void)cd_get(fd_i, 3);
    cd_dir(fd_d1, 2, 1, v & 3u);
    cd_dir(fd_d0, 14, 1, (v >> 2) & 0x3FFFu);
    dir_out = 1;
}

static void cd_bus_in(void)
{
    if (dir_out) { cd_dir(fd_d1, 2, 0, 0); cd_dir(fd_d0, 14, 0, 0); dir_out = 0; }
    if (wr_hi) { cd_out(O_WR, 0); wr_hi = 0; }
}

static void cd_wait(void)
{
    uint32_t n = 0;
    while ((uint32_t)(cd_get(fd_i, 3) & 1u) != req)
        if (++n > 200000u) { timeouts++; return; }
}

static void cd_pw(uint32_t v)   { cd_bus_out(v & 0xFFFFu); req ^= 1u; cd_out(O_REQ, (int)req); cd_wait(); }
static uint32_t cd_pr(void)
{
    cd_bus_in(); req ^= 1u; cd_out(O_REQ, (int)req); cd_wait();
    return (uint32_t)((cd_get(fd_d1, 2) & 3u) | ((cd_get(fd_d0, 14) & 0x3FFFu) << 2));
}
static uint32_t cd_lev(void)
{
    uint64_t i = cd_get(fd_i, 3);
    return ((i & 2u) ? B_IRQ : 0u) | ((i & 4u) ? B_RDY : 0u) | ((i & 1u) << L_ACK);
}

/* ------------------------------------------------------------ direct registers */
static inline uint32_t wait_ack(void)
{
    uint32_t v, n = 0;
    for (;;) {
        v = RD(g1, R_EXT);
        if (((v >> L_ACK) & 1u) == req) return v;
        if (++n > ACK_TMO) { timeouts++; return v; }
    }
}

static inline void toggle_req(void)
{
    req ^= 1u;
    WR(g1, R_DRH, (1u << (L_REQ)) | (req << (L_REQ - 16)));      /* mask bit 16+2, data bit 2 */
}

static inline void d_put(uint32_t v, int force)                 /* D0/D1 and then D2-D15; before REQ */
{
    uint32_t a = (v & 3u) << 9, b = w0lo[v & 0xFFu] | w0hi[(v >> 8) & 0xFFu];
    if (force || a != d1_sh) { d1_sh = a; WR(g1, R_DRL, (G1_D << 16) | a); }
    if (force || b != d0_sh) { d0_sh = b; WR(g0, R_DRL, (G0_D << 16) | b); }
}

static inline void bus_out(uint32_t v)
{
    if (!wr_hi) { WR(g1, R_DRH, (1u << L_WR) | (1u << (L_WR - 16))); wr_hi = 1; }
    (void)RD(g1, R_EXT);                                        /* WR=1 already at the pin: the FPGA releases D */
    d_put(v, 1);                                                /* value first, then direction */
    WR(g1, R_DDRL, (G1_D << 16) | G1_D);
    WR(g0, R_DDRL, (G0_D << 16) | G0_D);
    dir_out = 1;
}

static inline void bus_in(void)
{
    if (dir_out) {
        WR(g0, R_DDRL, G0_D << 16); WR(g1, R_DDRL, G1_D << 16);
        (void)RD(g0, R_DDRL);                                   /* the Lyra's D as input before WR=0 */
        dir_out = 0;
    }
    if (wr_hi) { WR(g1, R_DRH, 1u << L_WR); wr_hi = 0; }
}

static inline void pw(uint32_t v)
{
    v &= 0xFFFFu;
    if (__builtin_expect(ly_lento, 0)) { cd_pw(v); return; }
    if (dir_out) d_put(v, 0); else bus_out(v);
    toggle_req();
    (void)wait_ack();
}

static inline uint32_t pr(void)
{
    uint32_t e1, e0;
    if (__builtin_expect(ly_lento, 0)) return cd_pr();
    bus_in();
    toggle_req();
    e1 = wait_ack();
    if (ly_relee) e1 = RD(g1, R_EXT);
    e0 = RD(g0, R_EXT);
    return r0lo[e0 & 0x7Fu] | r0hi[(e0 >> 7) & 0x7Fu] | ((e1 >> 9) & 3u);
}

/* 1.2: idle D = the 16 lines as inputs with WR=1 read almost all 1 (pull-ups in the core).
   A core that drives those pins (e.g. to ground) does not pass: the service does not write to D until they are idle. */
static inline int bus_reposo(void)
{
    uint32_t e0, e1;
    if (dir_out) { WR(g0, R_DDRL, G0_D << 16); WR(g1, R_DDRL, G1_D << 16); dir_out = 0; }   /* the Lyra's D as input */
    if (!wr_hi) { WR(g1, R_DRH, (1u << L_WR) | (1u << (L_WR - 16))); wr_hi = 1; }           /* WR=1: the FPGA does not drive D */
    e1 = RD(g1, R_EXT); e0 = RD(g0, R_EXT);
    return __builtin_popcount(r0lo[e0 & 0x7Fu] | r0hi[(e0 >> 7) & 0x7Fu] | ((e1 >> 9) & 3u)) >= 12;
}

static inline uint32_t LEV(void) { return __builtin_expect(ly_lento, 0) ? cd_lev() : RD(g1, R_EXT); }

#ifndef LYRA_FAKE
static unsigned long ly_base(int fd)              /* /sys/bus/gpio/devices/gpiochipN -> .../ff940000.gpio/... */
{
    struct gpiochip_info ci; char p[96], l[256];
    memset(&ci, 0, sizeof ci);
    if (ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &ci)) return 0;
    snprintf(p, sizeof p, "/sys/bus/gpio/devices/%s", ci.name);
    ssize_t k = readlink(p, l, sizeof l - 1);
    if (k <= 0) return 0;
    l[k] = 0;
    char *e = strstr(l, ".gpio/");
    if (!e) return 0;
    char *b = e; while (b > l && b[-1] != '/') b--;
    return strtoul(b, NULL, 16);
}

static volatile uint32_t *ly_map(unsigned long base)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return NULL;
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)base);
    close(fd);
    return p == MAP_FAILED ? NULL : (volatile uint32_t *)p;
}

static int init_gpio(void)
{
    int c0 = ly_chip("gpio0", 0), c1 = ly_chip("gpio1", 1);
    if (c0 < 0 || c1 < 0) { fprintf(stderr, "No se abren /dev/gpiochip0/1: %s\n", strerror(errno)); return -1; }
    fd_i = ly_request(c1, ly_i, 3, GPIO_V2_LINE_FLAG_INPUT, 0, "ACK/IRQ/READY");
    if (fd_i < 0) return -1;
    fd_d0 = ly_request(c0, ly_d0, 14, GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP, 0, "ARM_D2..D15 (gpio0)");
    fd_d1 = ly_request(c1, ly_d1, 2, GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP, 0, "ARM_D0..D1 (gpio1)");
    if (fd_d0 < 0 || fd_d1 < 0) return -1;
    req = (uint32_t)(cd_get(fd_i, 3) & 1u);                    /* REQ follows ACK: no transfer pending */
    ovals = (req << O_REQ) | (1u << O_WR);                      /* WR=1: nobody drives D */
    fd_o = ly_request(c1, ly_o, 3, GPIO_V2_LINE_FLAG_OUTPUT, ovals, "REQ/WR/CLK");
    if (fd_o < 0) return -1;
    wr_hi = 1; dir_out = 0;
    ly_tables();
    if (!ly_lento) {
        unsigned long b0 = ly_base(c0), b1 = ly_base(c1);
        if (!b0 || !b1 || !(g0 = ly_map(b0)) || !(g1 = ly_map(b1))) {
            fprintf(stderr, "Sin /dev/mem: sigo por chardev (--lento, muy lento)\n");
            ly_lento = 1;
        } else {
            d0_sh = RD(g0, R_DRL) & G0_D; d1_sh = RD(g1, R_DRL) & G1_D;
            if (opt_verbose) fprintf(stderr, "GPIO directo: gpio0 @%08lX  gpio1 @%08lX\n", b0, b1);
        }
    }
    close(c0); close(c1);
    ly_ok = 1;
    return 0;
}

static void release_gpio(void)                    /* the Lyra's D as input, WR=0 (the FPGA drives D), REQ still */
{
    if (!ly_ok) return;
    if (ly_lento) cd_bus_in(); else bus_in();
    cd_dir(fd_d1, 2, 0, 0); cd_dir(fd_d0, 14, 0, 0);
    ovals = (req << O_REQ);
    cd_dir(fd_o, 3, 1, ovals);
    close(fd_d0); close(fd_d1); close(fd_o); close(fd_i);
    fd_d0 = fd_d1 = fd_o = fd_i = -1;
    ly_ok = 0;
}
#else
static int init_gpio(void)
{
    lyra_fake_init(&g0, &g1);
    ly_tables();
    d0_sh = RD(g0, R_DRL) & G0_D; d1_sh = RD(g1, R_DRL) & G1_D;
    WR(g1, R_DRH, (1u << L_WR) | (1u << (L_WR - 16)));         /* like the chardev: WR=1, REQ = ACK, outputs */
    req = (RD(g1, R_EXT) >> L_ACK) & 1u;
    WR(g1, R_DRH, (1u << L_REQ) | (req << (L_REQ - 16)));
    WR(g1, R_DDRH, (((1u << (L_REQ - 16)) | (1u << (L_WR - 16))) << 16) | (1u << (L_REQ - 16)) | (1u << (L_WR - 16)));
    wr_hi = 1; dir_out = 0; ly_ok = 1;
    return 0;
}
static void release_gpio(void) { if (ly_ok) bus_in(); ly_ok = 0; }
#endif

#endif
