/*
 * falcon_fpu_lyra 1.3 - 68882 FPU of the Falcon030 (QM10CL120 + v7.F) served by the Luckfox Lyra (RK3506G2)
 *
 * Port of tools/falcon_fpu (Falcon_MiSTer, apolkosnik): the $E90000 mailbox is not in a DDR3 but in the
 * dual-port RAM of falcon_fpu_mbox_lyra (FPGA), reached through the ARM bus rev21 with the pi68k_kernel
 * protocol (layer lyra_gpio.h). Same engine as on MiSTer: Hatari fpp.c + softfloat (engine/, hatari/).
 * The core's falcon_fpu_bridge does not change.
 *
 * Link (falcon_fpu_link.sv), 16-bit words:
 *   2000|r  read register r (0 ID 4650, 1 VERSION, 9 STATUS 5A00)      the next transfer is R
 *   A000|a  read mailbox word a (a = guest offset / 2)                 the next transfer is R
 *   B000|a  write mailbox word a                                       the next word is the data
 *   C000|a  read burst from a (core VERSION >= 2): every read gives the next word
 *   D000|a  write burst from a (core VERSION >= 2): then N and N words
 *   1.1: with bursts the request is read at once (RSEQ..IADDR and operand) and the result is written at
 *   once; FLAGS (informative only, the bridge reads STATUS) is no longer written.
 *   E000    compact request (core VERSION >= 3): {KIND[2:0],RSEQ[12:0]}, CMD and the operand from +$110
 *   F000|s  response (VERSION >= 3): STATUS = {RSEQ[3:0], s[11:0]} in a single word
 *   1.3: with them a register-to-register operation crosses the bus with 4 words (10 before).
 *   1.2: if the core is reloaded without power-off (another Falcon version, same ID) the new mailbox is
 *   empty: MAGIC is also checked every 0.5 s and the FPU is announced again with the right bursts.
 *   Mailbox words are big-endian guest words. IRQ (GPIO1_D2) = there is an unanswered request: it rises
 *   when the bridge writes RSEQ (+$100) and falls when the Lyra writes STATUS (+$200).
 *
 * Mailbox (docs/FPU_ARM.md of Falcon_MiSTer):
 *   +$000 MAGIC $4650  +$002 HEARTBEAT (every 10 ms)  +$004 VERSION 4                    Lyra -> FPGA
 *   +$100 RSEQ (last) +$102 KIND +$104 CMD +$106 AUX +$108 NBYTES +$10A/+$10C IADDR
 *   +$110.. operand bytes                                                               FPGA -> Lyra
 *   +$200 STATUS (last) +$202 FLAGS +$210.. result bytes                                Lyra -> FPGA
 *
 * Modes:
 *   falcon_fpu_lyra [op]              serves the FPU if the loaded core is the Falcon (ID 4650)
 *   falcon_fpu_lyra --despacho [op]   automatic start (S99lyra): waits for a known core;
 *                                     Falcon (4650) -> serves the FPU until the core changes;
 *                                     Minimig-Lyra (5068) -> releases the bus and exits with 10 (the script
 *                                     then runs lyra68k_emu --servicio, if present)
 *   falcon_fpu_lyra --id              ID and VERSION of the loaded core
 *   falcon_fpu_lyra --ping [N]        mailbox test over the bus (+$3C0..+$3FF, not used by the bridge)
 * Options: --cpu N (2)  --sin-rt (no SCHED_FIFO)  --stats  --v (verbose)  --lento (slow chardev access)  --relee
 * Only one program on the bus: lock /dev/shm/lyra68k.lock (the same one as lyra68k_emu).
 * Manual use: if /dev/shm/lyra68k.manual exists the service releases the bus (like lyra68k_emu).
 * The log messages are in Spanish. GPL v2 or later (as Hatari).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "fpu_request.h"

/* musl leaves sched_setscheduler() unimplemented (ENOSYS): direct system call */
static int set_sched(int pol, const struct sched_param *sp) { return (int)syscall(SYS_sched_setscheduler, 0, pol, sp); }

#define FPL_VERSION "1.3"

/* ---------------------------------------------------------------- GPIO (lyra_gpio.h) */
static int dir_out, wr_hi;
static uint32_t req;
static unsigned long timeouts;
static int opt_verbose;
#ifdef LYRA_FAKE
volatile int fpl_stop;                            /* the co-simulation sets it to 1 at the end */
#define stop fpl_stop
#else
static volatile sig_atomic_t stop;
#endif
#include "lyra_gpio.h"

#define C_NOP      0x0000u
#define C_RD(r)    (0x2000u | (r))
#define C_MRD      0xA000u
#define C_MWR      0xB000u
#define C_MRB      0xC000u
#define C_MWB      0xD000u
#define C_PET      0xE000u
#define C_RESP     0xF000u
#define ID_FALCON  0x4650u
#define ID_MINIMIG 0x5068u
#define FPU_MAGIC  0x4650u
#define FPU_VERS   4u

#define HB_NS      10000000LL                     /* heartbeat every 10 ms (the bridge: <100 ms) */
#define IDCHK_NS   500000000LL                    /* core check every 0.5 s */
#define SPIN_NS    1000000LL                      /* after a request, continuous polling for 1 ms ... */
#define NAP_NS     50000L                         /* ... then every 50 us */
#define RUN_NS     1800000LL                      /* SCHED_FIFO: at most this long without sleeping ... */
#define GIVE_NS    200000L                        /* ... and then give the CPU to Linux */
#define STATS_NS   5000000000LL
#define POLL_BATCH 32

/* mailbox words (guest offset / 2) */
enum { A_MAGIC = 0x000, A_HB = 0x001, A_VER = 0x002,
       A_RSEQ = 0x080, A_KIND = 0x081, A_CMD = 0x082, A_AUX = 0x083, A_RNB = 0x084,
       A_IAH = 0x085, A_IAL = 0x086, A_RDATA = 0x088,
       A_STAT = 0x100, A_FLAGS = 0x101, A_ADATA = 0x108, A_PING = 0x1E0 };

static int opt_cpu = 2, opt_rt = 1, opt_stats;
static char manual_flag[64] = "/dev/shm/lyra68k.manual", lock_path[64] = "/dev/shm/lyra68k.lock";

static uint32_t rreg(unsigned r) { pw(C_RD(r & 0xFu)); return pr() & 0xFFFFu; }
static uint16_t mrd(unsigned a) { pw(C_MRD | (a & 0x1FFu)); return (uint16_t)pr(); }
/* If the command gets no ACK (FPGA being reloaded) the data is not sent: another core would take it as a command */
static void mwr(unsigned a, uint16_t v)
{
	unsigned long t = timeouts;
	pw(C_MWR | (a & 0x1FFu));
	if (timeouts == t) pw(v);
}
static int burst;                                 /* link VERSION if >= 2 (2 bursts, 3 compact request); 0 without them */
/* n words from a: one command word and n reads without turning the bus around */
static void mrdn(unsigned a, uint16_t *v, int n)
{
	if (!burst) { for (int i = 0; i < n; i++) v[i] = mrd(a + (unsigned)i); return; }
	unsigned long t = timeouts;
	pw(C_MRB | (a & 0x1FFu));
	if (timeouts != t) { for (int i = 0; i < n; i++) v[i] = 0; return; }
	for (int i = 0; i < n; i++) v[i] = (uint16_t)pr();
}
/* continues the read burst opened by mrdn (next address) */
static void mrdmore(unsigned a, uint16_t *v, int n)
{
	if (!burst) { for (int i = 0; i < n; i++) v[i] = mrd(a + (unsigned)i); return; }
	for (int i = 0; i < n; i++) v[i] = (uint16_t)pr();
}
static void mwrn(unsigned a, const uint16_t *v, int n)
{
	if (n <= 0) return;
	if (!burst || n == 1) { for (int i = 0; i < n; i++) mwr(a + (unsigned)i, v[i]); return; }
	unsigned long t = timeouts;
	pw(C_MWB | (a & 0x1FFu));
	if (timeouts != t) return;
	pw((uint32_t)n);
	for (int i = 0; i < n; i++) pw(v[i]);
}

static int64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec;
}

#ifndef LYRA_FAKE
static void on_signal(int s) { (void)s; stop = 1; }
#endif

/* ---------------------------------------------------------------- real time */
static int rt_active;
static void rt_on(void)
{
#ifndef LYRA_FAKE
	if (!opt_rt || rt_active) return;
	cpu_set_t set;
	CPU_ZERO(&set);
	CPU_SET(opt_cpu, &set);
	if (opt_cpu >= 0 && sched_setaffinity(0, sizeof set, &set))
		fprintf(stderr, "aviso: sin afinidad a la CPU %d: %s\n", opt_cpu, strerror(errno));
	struct sched_param sp = { .sched_priority = 50 };
	if (set_sched(SCHED_FIFO, &sp)) fprintf(stderr, "aviso: sin SCHED_FIFO: %s\n", strerror(errno));
	(void)mlockall(MCL_CURRENT | MCL_FUTURE);
	rt_active = 1;
#endif
}
static void rt_off(void)
{
#ifndef LYRA_FAKE
	if (!rt_active) return;
	struct sched_param sp = { .sched_priority = 0 };
	(void)set_sched(SCHED_OTHER, &sp);
	(void)munlockall();
	rt_active = 0;
#endif
}

/* ---------------------------------------------------------------- statistics */
static const char *kind_name[6] = { "?", "exec", "reset", "cond", "save", "restore" };
static struct { uint64_t n[6], ns[6], eng[6], max_ns, spur; } st;
static unsigned long n_req;

static void stats_print(const char *when)
{
	uint64_t n = 0;
	for (int k = 1; k < 6; k++) n += st.n[k];
	if (!n && !st.spur) return;
	printf("falcon_fpu_lyra: %s: %llu peticiones (IRQ sin peticion nueva: %llu)\n", when,
	       (unsigned long long)n, (unsigned long long)st.spur);
	for (int k = 1; k < 6; k++)
		if (st.n[k])
			printf("  %-7s %9llu  servicio %7.2f us (motor %6.2f us, bus %6.2f us)\n", kind_name[k],
			       (unsigned long long)st.n[k], st.ns[k] / 1e3 / st.n[k], st.eng[k] / 1e3 / st.n[k],
			       (st.ns[k] - st.eng[k]) / 1e3 / st.n[k]);
	printf("  servicio mas largo %.2f us   timeouts del bus %lu\n", st.max_ns / 1e3, timeouts);
	fflush(stdout);
	memset(&st, 0, sizeof st);
}

/* ---------------------------------------------------------------- requests */
static uint16_t seen;

/* Serves the mailbox request if it is new (RSEQ different from the last one answered). 1 = served. */
static int serve(void)
{
	uint8_t in[FPU_REQ_MAX + 4], out[FPE_MAXIO + 4];
	int64_t t0 = opt_stats ? now_ns() : 0, te0 = 0, te1 = 0;
	uint16_t h[7] = { 0 };                        /* RSEQ KIND CMD AUX NBYTES IADDR(2) */
	uint16_t kind, cmd = 0, aux = 0, seq;
	int n = 0, out_len = 0;
	uint32_t iaddr = 0;
	if (burst >= 3) {                             /* compact request: only what is needed crosses the bus */
		static const uint8_t fmt_n[8] = { 4, 4, 12, 12, 2, 8, 1, 0 };   /* L S X P W D B, 7 = FMOVECR */
		uint16_t w[FPU_REQ_MAX / 2 + 1];
		pw(C_PET);
		seq = (uint16_t)pr();
		if (!((seq ^ seen) & 0x1FFFu)) { st.spur++; return 0; }
		seen = seq & 0x1FFFu;
		kind = seq >> 13;
		if (kind == FPU_KIND_EXEC || kind == FPU_KIND_COND || kind == FPU_KIND_RESTORE) cmd = (uint16_t)pr();
		unsigned cls = cmd >> 13, fmt = (cmd >> 10) & 7;
		if (kind == FPU_KIND_EXEC && cls == 2) {  /* <ea>,FPn: the size comes from the format */
			n = fmt_n[fmt];
			for (int i = 0; i < n; i += 2) w[i >> 1] = (uint16_t)pr();
		} else if (kind == FPU_KIND_RESTORE || (kind == FPU_KIND_EXEC && (cls == 4 || cls == 6))) {
			mrdn(A_AUX, h + 3, 2);
			aux = h[3];
			n = h[4] > FPU_REQ_MAX ? FPU_REQ_MAX : h[4];
			if (n) mrdn(A_RDATA, w, (n + 1) >> 1);
		} else if (kind == FPU_KIND_EXEC && ((cls == 3 && fmt == 7) || cls == 7))
			aux = mrd(A_AUX);                     /* k-factor or dynamic list */
		for (int i = 0; i < n; i += 2) {
			in[i] = (uint8_t)(w[i >> 1] >> 8);
			in[i + 1] = (uint8_t)w[i >> 1];
		}
		if (kind == FPU_KIND_EXEC && (fpe_fpcr() & 0x7f00)) {
			mrdn(A_IAH, h + 5, 2);
			iaddr = (uint32_t)h[5] << 16 | h[6];
		}
	} else {
		if (burst) mrdn(A_RSEQ, h, 7);                /* one burst */
		else h[0] = mrd(A_RSEQ);
		seq = h[0];
		if (seq == seen) { st.spur++; return 0; }   /* IRQ still high for a moment after our STATUS */
		seen = seq;
		if (!burst) {                                 /* core without bursts: only what is needed */
			h[1] = mrd(A_KIND);
			if (h[1] == FPU_KIND_EXEC || h[1] == FPU_KIND_COND || h[1] == FPU_KIND_RESTORE) { h[2] = mrd(A_CMD); h[3] = mrd(A_AUX); }
		}

		kind = h[1];
		if (kind == FPU_KIND_EXEC || kind == FPU_KIND_COND || kind == FPU_KIND_RESTORE) {
			cmd = h[2];
			aux = h[3];
		}
		unsigned cls = cmd >> 13;
		int need_n  = kind == FPU_KIND_RESTORE || (kind == FPU_KIND_EXEC && (cls == 2 || cls == 4 || cls == 6));
		int need_ia = kind == FPU_KIND_EXEC && (fpe_fpcr() & 0x7f00);
		if (need_n) {
			if (!burst) h[4] = mrd(A_RNB);
			n = h[4];
			if (n > FPU_REQ_MAX) n = FPU_REQ_MAX;
			uint16_t w[FPU_REQ_MAX / 2 + 1];
			int nw = (n + 1) >> 1;
			if (burst) mrdmore(A_RDATA - 1, w, nw + 1);   /* +$10E (gap) and then the operand from +$110 */
			else for (int i = 0; i < nw; i++) w[1 + i] = mrd(A_RDATA + (unsigned)i);
			for (int i = 0; i < n; i += 2) {
				in[i] = (uint8_t)(w[1 + (i >> 1)] >> 8);
				in[i + 1] = (uint8_t)w[1 + (i >> 1)];
			}
		}
		if (need_ia) {
			if (!burst) { h[5] = mrd(A_IAH); h[6] = mrd(A_IAL); }
			iaddr = (uint32_t)h[5] << 16 | h[6];
		}
	}

	if (opt_stats) te0 = now_ns();
	uint16_t flags = fpu_request(kind, cmd, aux, iaddr, in, n, out, &out_len);
	uint32_t fpsr = fpe_fpsr();
	if (opt_stats) te1 = now_ns();

	if (out_len > 0) {
		uint16_t w[FPE_MAXIO / 2 + 2];
		int nw = (out_len + 1) >> 1;
		for (int i = 0; i < out_len; i += 2)
			w[i >> 1] = (uint16_t)(out[i] << 8 | (i + 1 < out_len ? out[i + 1] : 0));
		mwrn(A_ADATA, w, nw);
	}
	if (!burst) mwr(A_FLAGS, flags);              /* informative: the bridge only reads STATUS */
	if (burst >= 3) pw(C_RESP | (fpu_status(seq, flags, fpsr) & 0xFFFu));   /* the FPGA adds RSEQ[3:0] */
	else mwr(A_STAT, fpu_status(seq, flags, fpsr)); /* last: the bridge reads it and the IRQ falls */
	n_req++;

	if (opt_stats) {
		int64_t t1 = now_ns();
		unsigned k = kind < 6 ? kind : 0;
		st.n[k]++;
		st.ns[k] += (uint64_t)(t1 - t0);
		st.eng[k] += (uint64_t)(te1 - te0);
		if ((uint64_t)(t1 - t0) > st.max_ns) st.max_ns = (uint64_t)(t1 - t0);
	}
	if (opt_verbose) {
		printf("seq %04x kind %u cmd %04x aux %04x in %d -> out %d flags %04x fpsr %08x\n",
		       seq, kind, cmd, aux, n, out_len, flags, fpsr);
		fflush(stdout);
	}
	return 1;
}

/* Serves the FPU with the Falcon core already checked. 0 = stop or manual use, 4 = the core has changed. */
static int service(void)
{
	fpe_reset();
	seen = mrd(A_RSEQ);                           /* do not answer what was posted before start-up */
	mwr(A_FLAGS, 0);
	mwr(A_STAT, fpu_status(seen, 0, 0));
	uint16_t hb = mrd(A_HB);
	mwr(A_VER, FPU_VERS);
	mwr(A_MAGIC, FPU_MAGIC);                      /* the bridge sees the FPU as soon as the heartbeat moves */
	printf("falcon_fpu_lyra %s: FPU 68882 en servicio (CPU %d%s%s)\n", FPL_VERSION, opt_cpu,
	       opt_rt ? ", SCHED_FIFO" : "", burst >= 3 ? ", peticion compacta" : burst ? ", rafagas" : "");
	fflush(stdout);
	rt_on();

	int64_t t = now_ns(), next_hb = t, next_id = t + IDCHK_NS, last_req = t, last_nap = t,
	        next_st = t + STATS_NS;
	unsigned long to0 = timeouts;
	int rc = 0;
	while (!stop) {
		int got = 0;
		for (int i = 0; i < POLL_BATCH; i++)
			if (LEV() & B_IRQ) got |= serve();
		t = now_ns();
		if (got) last_req = t;
		if (t >= next_hb) {
			mwr(A_HB, ++hb);
			next_hb += HB_NS;
			if (next_hb < t) next_hb = t + HB_NS;
		}
		if (t >= next_id || timeouts != to0) {
			uint32_t id = rreg(0);
			if (id != ID_FALCON) {
				printf("falcon_fpu_lyra: el core ya no es el Falcon (ID=%04X), suelto la FPU\n", id);
				rc = 4;
				break;
			}
			if (mrd(A_MAGIC) != FPU_MAGIC) {      /* same ID but empty mailbox: core reloaded */
				printf("falcon_fpu_lyra: core Falcon recargado, vuelvo a anunciar la FPU\n");
				rc = 4;
				break;
			}
			to0 = timeouts;
			next_id = t + IDCHK_NS;
			if (!access(manual_flag, F_OK)) { printf("falcon_fpu_lyra: uso manual, suelto el bus\n"); break; }
		}
		if (opt_stats && t >= next_st) { stats_print("ultimos 5 s"); next_st = t + STATS_NS; }
		if (t - last_req > SPIN_NS) {
			struct timespec nap = { 0, NAP_NS };
			nanosleep(&nap, NULL);
			last_nap = t;
		} else if (rt_active && t - last_nap > RUN_NS) {
			struct timespec give = { 0, GIVE_NS };
			nanosleep(&give, NULL);
			last_nap = now_ns();
		}
	}
	rt_off();
	if (rc != 4) mwr(A_MAGIC, 0);                 /* the FPU disappears at once */
	if (opt_stats) stats_print("al salir");
	printf("falcon_fpu_lyra: %lu peticiones servidas\n", n_req);
	fflush(stdout);
	return rc;
}

/* ---------------------------------------------------------------- bus: lock, resync, ID */
static int lock_fd = -1;
static int take_lock(int wait)
{
	lock_fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0666);
	for (int w = 0; lock_fd >= 0 && flock(lock_fd, LOCK_EX | LOCK_NB); w++) {
		if (!wait && w >= 5) { fprintf(stderr, "FALLO: otro programa tiene el bus (lyra68k_emu?)\n"); return -1; }
		if (wait && w == 0) printf("falcon_fpu_lyra: otro programa tiene el bus, espero\n"), fflush(stdout);
		if (stop) return -1;
		sleep(1);
	}
	return 0;
}

static void resync(void) { pw(C_NOP); (void)pr(); (void)pr(); }

static int open_bus(int wait)
{
	if (take_lock(wait)) return -1;
	if (init_gpio()) return -1;
	return 0;
}

/* ---------------------------------------------------------------- modes */
static int mode_despacho(void)
{
	for (int said = 0; !stop && !access(manual_flag, F_OK); said = 1) {
		if (!said) printf("falcon_fpu_lyra: en espera (uso manual)\n"), fflush(stdout);
		sleep(1);
	}
	if (stop || open_bus(1)) return 0;
	for (int tries = 0; !stop; tries++) {
		if (!access(manual_flag, F_OK)) break;
		if (!ly_lento && !bus_reposo()) {         /* do not drive D if the loaded core holds the lines */
			if (!(tries % 60)) printf("falcon_fpu_lyra: ARM_D no esta en reposo (core sin bus ARM?), espero\n"), fflush(stdout);
			sleep(1);
			continue;
		}
		resync();
		uint32_t id = rreg(0), ver = rreg(1);
		if (id == ID_FALCON) {
			printf("falcon_fpu_lyra: core Falcon030 (ID=%04X VERSION=%04X)\n", id, ver), fflush(stdout);
			timeouts = 0;
			burst = ver >= 2 && ver < 0x100 && !getenv("FPL_SIN_RAFAGAS") ? (int)ver : 0;
			if (service() != 4) break;            /* stop or manual use */
			tries = -1;
			continue;
		}
		if (id == ID_MINIMIG) {
			printf("falcon_fpu_lyra: core Minimig-Lyra (ID=%04X): el bus es de lyra68k_emu\n", id), fflush(stdout);
			release_gpio();
			return 10;
		}
		if (!(tries % 60)) printf("falcon_fpu_lyra: esperando un core con bus ARM (ID=%04X)\n", id), fflush(stdout);
		sleep(1);
	}
	release_gpio();
	return 0;
}

static int mode_serve(void)
{
	if (open_bus(0)) return 2;
	resync();
	uint32_t id = rreg(0), ver = rreg(1);
	printf("falcon_fpu_lyra %s  core ID=%04X VERSION=%04X%s\n", FPL_VERSION, id, ver,
	       timeouts ? "  (sin ACK de la FPGA)" : "");
	if (id != ID_FALCON) {
		printf("FALLO: el core cargado no es el Falcon030 v0.2 (esperado ID=%04X)\n", ID_FALCON);
		release_gpio();
		return 3;
	}
	timeouts = 0;
	burst = ver >= 2 && ver < 0x100 && !getenv("FPL_SIN_RAFAGAS") ? (int)ver : 0;
	int rc = service();
	release_gpio();
	return rc;
}

static int mode_id(void)
{
	if (open_bus(0)) return 2;
	resync();
	uint32_t id = rreg(0), ver = rreg(1), sta = rreg(9);
	printf("core ID=%04X VERSION=%04X STATUS=%04X%s\n", id, ver, sta, timeouts ? "  (sin ACK de la FPGA)" : "");
	release_gpio();
	return id == ID_FALCON ? 0 : 3;
}

static int mode_ping(long loops)
{
	if (open_bus(0)) return 2;
	resync();
	uint32_t id = rreg(0);
	if (id != ID_FALCON) { printf("FALLO: core ID=%04X (no es el Falcon)\n", id); release_gpio(); return 3; }
	unsigned long bad = 0, words = 0;
	uint32_t x = 0x1234567u;
	int64_t t0 = now_ns();
	for (long l = 0; l < loops && !stop; l++) {
		uint16_t pat[32];
		for (int i = 0; i < 32; i++) { x = x * 1103515245u + 12345u; pat[i] = (uint16_t)(x >> 8); }
		if (l == 0) { pat[0] = 0x0000; pat[1] = 0xFFFF; pat[2] = 0xAAAA; pat[3] = 0x5555; }
		for (int i = 0; i < 32; i++) mwr(A_PING + (unsigned)i, pat[i]);
		for (int i = 0; i < 32; i++) {
			uint16_t r = mrd(A_PING + (unsigned)i);
			if (r != pat[i] && bad++ < 10) printf("  palabra %d: escrito %04X leido %04X\n", i, pat[i], r);
		}
		words += 64;
	}
	double s = (now_ns() - t0) / 1e9;
	printf("ping: %lu accesos al buzon, %lu errores, %lu timeouts, %.0f accesos/s (%.2f us/acceso)  IRQ=%d\n",
	       words, bad, timeouts, words / s, s * 1e6 / (words ? words : 1), !!(LEV() & B_IRQ));
	release_gpio();
	return bad || timeouts ? 1 : 0;
}

static void usage(void)
{
	printf("falcon_fpu_lyra %s · FPU 68882 del Falcon030 (QM10CL120 v7.F) en la Lyra\n"
	       "  falcon_fpu_lyra [op]             sirve la FPU (core Falcon cargado)\n"
	       "  falcon_fpu_lyra --despacho [op]  arranque automatico: Falcon -> FPU; Minimig-Lyra -> sale con 10\n"
	       "  falcon_fpu_lyra --id             ID del core cargado\n"
	       "  falcon_fpu_lyra --ping [N]       prueba del buzon por el bus (N vueltas de 64 accesos, 1000)\n"
	       "  op: --cpu N (2)  --sin-rt  --stats  --v  --lento  --relee\n", FPL_VERSION);
}

int main(int argc, char **argv)
{
	int m = 0;
	long ping_n = 1000;
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--despacho")) m = 1;
		else if (!strcmp(argv[i], "--id")) m = 2;
		else if (!strcmp(argv[i], "--ping")) { m = 3; if (i + 1 < argc && argv[i + 1][0] != '-') ping_n = atol(argv[++i]); }
		else if (!strcmp(argv[i], "--cpu") && i + 1 < argc) opt_cpu = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--sin-rt")) opt_rt = 0;
		else if (!strcmp(argv[i], "--stats")) opt_stats = 1;
		else if (!strcmp(argv[i], "--v")) opt_verbose = 1;
#ifndef LYRA_FAKE
		else if (!strcmp(argv[i], "--lento")) ly_lento = 1;
#endif
		else if (!strcmp(argv[i], "--relee")) ly_relee = 1;
		else { usage(); return strcmp(argv[i], "--help") && strcmp(argv[i], "-h") ? 1 : 0; }
	}
	if (access("/dev/shm", W_OK)) {
		snprintf(manual_flag, sizeof manual_flag, "/tmp/lyra68k.manual");
		snprintf(lock_path, sizeof lock_path, "/tmp/lyra68k.lock");
	}
#ifndef LYRA_FAKE
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGHUP, SIG_IGN);
#endif
	switch (m) {
	case 1:  return mode_despacho();
	case 2:  return mode_id();
	case 3:  return mode_ping(ping_n);
	default: return mode_serve();
	}
}
