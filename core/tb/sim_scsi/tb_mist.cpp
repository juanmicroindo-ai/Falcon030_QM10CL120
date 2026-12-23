// tb_mist.cpp - falcon_fdc + falcon_scsi + falcon_sd_bridge (QM10CL120 port)
// against a model of MiST user_io (4 images, one block per request)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include "Vtb_mist_top.h"
#include "verilated.h"
static Vtb_mist_top *dut;
static uint64_t cycle = 0;
static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECKEQ(got, exp, what) do { checks++; if ((uint64_t)(got) != (uint64_t)(exp)) { fails++; \
	printf("FAIL: %s: got 0x%llx expected 0x%llx\n", what, (unsigned long long)(got), (unsigned long long)(exp)); } \
	else printf("  ok: %s = 0x%llx\n", what, (unsigned long long)(exp)); } while (0)

static void section(const char *s) { printf("--- %s  (t=%.2f ms)\n", s, cycle * 1000.0 / 32e6); }

// ---------------------------------------------------------------------------

static std::vector<uint8_t> ram(16 << 20);
static int dma_lat = 0; static bool dma_busy = false;
static uint32_t rng = 777;
static int rnd(int lo, int hi) { rng = rng * 1103515245u + 12345u; return lo + (int)((rng >> 8) % (uint32_t)(hi - lo + 1)); }
// MiST user_io SD model
static std::vector<uint8_t> img[4];
static uint32_t mnt_pulse = 0; static uint64_t mnt_size = 0;
struct Mist {
	int st = 0, unit = 0, wait = 0, cnt = 0; bool wr = false; uint32_t lba = 0;
	uint32_t ack = 0, addr = 0, dout = 0, strobe = 0; int errors = 0; uint64_t reqs = 0;
	std::vector<uint32_t> log;
	void step(uint32_t rd, uint32_t w, uint32_t l, uint32_t din) {
		strobe = 0;
		switch (st) {
		case 0: for (int u = 0; u < 4; u++) if (((rd | w) >> u) & 1) { unit = u; wr = (w >> u) & 1; lba = l; wait = rnd(200, 2000); st = 1; reqs++; log.push_back(l); break; } break;
		case 1: if (--wait <= 0) { ack = 1; cnt = 0; addr = 0; wait = rnd(4, 12); st = 2; } break;
		case 2: if (--wait <= 0) {
				addr = cnt;
				if (!wr) { uint64_t o = (uint64_t)lba * 512 + cnt; dout = o < img[unit].size() ? img[unit][o] : 0; strobe = 1; }
				else st = 4;
				if (st == 2) { cnt++; wait = rnd(4, 12); if (cnt == 512) { wait = rnd(4, 12); st = 3; } }
			} break;
		case 4: { uint64_t o = (uint64_t)lba * 512 + cnt; if (o < img[unit].size()) img[unit][o] = din;
				cnt++; wait = rnd(4, 12); st = (cnt == 512) ? 3 : 2; if (cnt == 512) wait = rnd(4, 12); } break;
		case 3: if (--wait <= 0) { ack = 0; st = 0; } break;
		}
	}
} mist;
static void tick() {
	mist.step(dut->m_rd, dut->m_wr, dut->m_lba, dut->m_din);
	bool ack = false; uint16_t rdata = 0;
	if (dut->dma_req && !dma_busy) { dma_busy = true; dma_lat = rnd(6, 20); }
	if (dma_busy && --dma_lat <= 0) {
		uint32_t a = (dut->dma_addr << 1) & 0xFFFFFE;
		if (dut->dma_we) { if (dut->dma_be & 2) ram[a] = dut->dma_wdata >> 8; if (dut->dma_be & 1) ram[a + 1] = dut->dma_wdata & 0xFF; }
		else rdata = (ram[a] << 8) | ram[a + 1];
		ack = true; dma_busy = false;
	}
	dut->clk = 1; dut->eval(); cycle++;
	dut->dma_ack = ack; dut->dma_rdata = rdata;
	dut->m_ack = mist.ack; dut->m_buff_addr = mist.addr; dut->m_dout = mist.dout; dut->m_dout_strobe = mist.strobe;
	dut->m_img_mounted = mnt_pulse; dut->m_img_size = mnt_size; mnt_pulse = 0;
	dut->clk = 0; dut->eval();
}
static void ticks(uint64_t n) { while (n--) tick(); }
static uint16_t bus(bool we, uint32_t byteaddr, bool uds, bool lds, uint16_t din) {
	dut->bus_cs = 1;
	dut->bus_stb = 1;
	dut->bus_we = we;
	dut->bus_addr = (byteaddr >> 1) & 7;
	dut->bus_uds = uds;
	dut->bus_lds = lds;
	dut->bus_din = din;
	int n = 0;
	uint16_t r = 0;
	for (;;) {
		tick();
		dut->bus_stb = 0;
		if (dut->bus_ack) { r = dut->bus_dout; break; }
		if (++n > 1000) { printf("FAIL: bus timeout at %06x\n", byteaddr); fails++; break; }
	}
	dut->bus_cs = 0;
	dut->bus_we = 0;
	tick();
	return r;
}
static uint16_t rw(uint32_t a) { return bus(false, a, true, true, 0); }
static void ww(uint32_t a, uint16_t v) { bus(true, a, true, true, v); }
static uint8_t rb(uint32_t a) { uint16_t v = bus(false, a, !(a & 1), a & 1, 0); return (a & 1) ? v & 0xFF : v >> 8; }
static void wb(uint32_t a, uint8_t v) { bus(true, a, !(a & 1), a & 1, (a & 1) ? v : (uint16_t)(v << 8)); }

enum { DMA_DATA = 0xFF8604, DMA_MODE = 0xFF8606, DMA_HI = 0xFF8609, DMA_MID = 0xFF860B, DMA_LO = 0xFF860D };

static void set_dma_addr(uint32_t a) { wb(DMA_LO, a & 0xFF); wb(DMA_MID, (a >> 8) & 0xFF); wb(DMA_HI, (a >> 16) & 0xFF); }
static uint32_t get_dma_addr() { return (rb(DMA_HI) << 16) | (rb(DMA_MID) << 8) | rb(DMA_LO); }

// NCR 5380 registers through the DMA chip: mode bit 3 = HDC, bits 2..0 = register
enum { R_DATA = 0, R_ICR = 1, R_MR = 2, R_TCR = 3, R_CSBSR = 4, R_BSR = 5, R_IDR = 6, R_RPI = 7 };
// the DMA direction bit (8) is kept while selecting registers: toggling it
// resets the FIFO and the sector count (FDC_ResetDMA)
static uint16_t dma_dir = 0;
static void ncr_wr(int reg, uint8_t v) { ww(DMA_MODE, dma_dir | 0x88 | reg); ww(DMA_DATA, v); }
static uint8_t ncr_rd(int reg) { ww(DMA_MODE, dma_dir | 0x88 | reg); return rw(DMA_DATA) & 0xFF; }

// ICR bits
enum { ICR_DBUS = 0x01, ICR_ATN = 0x02, ICR_SEL = 0x04, ICR_BSY = 0x08, ICR_ACK = 0x10, ICR_LA = 0x20, ICR_AIP = 0x40, ICR_RST = 0x80 };
// CSBSR bits
enum { CS_RST = 0x80, CS_BSY = 0x40, CS_REQ = 0x20, CS_SEL = 0x02 };
// BSR bits
enum { BS_EOD = 0x80, BS_DRQ = 0x40, BS_IRQ = 0x10, BS_PM = 0x08, BS_BERR = 0x04, BS_ATN = 0x02, BS_ACK = 0x01 };
// phases
enum { P_DO = 0, P_DI = 1, P_CMD = 2, P_ST = 3, P_MO = 6, P_MI = 7 };

// ---------------------------------------------------------------------------
// images
static const char *WORK = "work";
static std::string wpath(const char *n) { return std::string(WORK) + "/" + n; }
static uint8_t pat(uint32_t seed, uint64_t off) {
	uint64_t x = (uint64_t)seed * 0x9E3779B97F4A7C15ull + off * 0x2545F4914F6CDD1Dull;
	x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 32;
	return (uint8_t)x;
}
static void make_file(const std::string &p, uint64_t size, uint32_t seed) {
	chmod(p.c_str(), 0644);
	FILE *f = fopen(p.c_str(), "wb");
	std::vector<uint8_t> b(size);
	for (uint64_t i = 0; i < size; i++) b[i] = pat(seed, i);
	fwrite(b.data(), 1, size, f);
	fclose(f);
}
static std::vector<uint8_t> read_file(const std::string &p, uint64_t off, size_t n) {
	std::vector<uint8_t> b(n, 0);
	FILE *f = fopen(p.c_str(), "rb");
	if (f) { fseeko(f, off, SEEK_SET); size_t r = fread(b.data(), 1, n, f); (void)r; fclose(f); }
	return b;
}

// initiator (TOS-style NCR 5380 programming)
static bool wait_csbsr(uint8_t mask, uint8_t val, uint64_t max_clk) {
	uint64_t t0 = cycle;
	ww(DMA_MODE, dma_dir | 0x88 | R_CSBSR);
	while (cycle - t0 < max_clk) {
		if ((rw(DMA_DATA) & mask) == val) return true;
	}
	return false;
}

// arbitration + selection; returns true when the target answers with BSY
static bool select_target(int id, bool atn, bool arbitrate = true, uint64_t timeout = 20000) {
	ncr_wr(R_TCR, 0);
	ncr_wr(R_ICR, 0);
	ncr_wr(R_MR, 0);
	if (arbitrate) {
		ncr_wr(R_DATA, 0x80);                     // our ID 7
		ncr_wr(R_MR, 0x01);                       // arbitrate
		uint64_t t0 = cycle;
		while (!(ncr_rd(R_ICR) & ICR_AIP) && cycle - t0 < 2000) ;
		if (ncr_rd(R_ICR) & ICR_LA) { ncr_wr(R_MR, 0); return false; }
		ncr_wr(R_ICR, ICR_SEL | ICR_BSY | (atn ? ICR_ATN : 0));
		ncr_wr(R_DATA, 0x80 | (1 << id));
		ncr_wr(R_ICR, ICR_SEL | ICR_BSY | ICR_DBUS | (atn ? ICR_ATN : 0));
		ncr_wr(R_MR, 0);
		ncr_wr(R_ICR, ICR_SEL | ICR_DBUS | (atn ? ICR_ATN : 0));     // release BSY
	} else {
		ncr_wr(R_DATA, 0x80 | (1 << id));
		ncr_wr(R_ICR, ICR_SEL | ICR_DBUS | (atn ? ICR_ATN : 0));
	}
	bool ok = wait_csbsr(CS_BSY, CS_BSY, timeout);
	ncr_wr(R_ICR, atn ? ICR_ATN : 0);                // release SEL and the bus
	return ok;
}

static bool wait_req(uint64_t max_clk = 4000000) { return wait_csbsr(CS_REQ, CS_REQ, max_clk); }
static int cur_phase() { return (ncr_rd(R_CSBSR) >> 2) & 7; }

static bool pio_out(uint8_t b, uint8_t icr_extra = 0) {
	ncr_wr(R_DATA, b);
	ncr_wr(R_ICR, ICR_DBUS | icr_extra);
	ncr_wr(R_ICR, ICR_DBUS | ICR_ACK | icr_extra);
	bool ok = wait_csbsr(CS_REQ, 0, 100000);
	ncr_wr(R_ICR, icr_extra);
	return ok;
}
static int pio_in() {
	uint8_t b = ncr_rd(R_DATA);
	ncr_wr(R_ICR, ICR_ACK);
	bool ok = wait_csbsr(CS_REQ, 0, 100000);
	ncr_wr(R_ICR, 0);
	return ok ? b : -1;
}

struct Res {
	bool sel = false;
	int status = -1;
	int msg = -1;
	bool bus_free = false;
	std::vector<uint8_t> din;
	int phases_err = 0;
	uint32_t dma_end = 0;
	bool dma_irq = false;
	uint8_t bsr_after_dma = 0;
};

enum { NO_DMA = 0, DMA_IN = 1, DMA_OUT = 2 };

struct Cmd {
	int id = 0;
	std::vector<uint8_t> cdb;
	std::vector<uint8_t> dout;            // PIO data out
	std::vector<uint8_t> msgs;            // message out bytes (ATN selection) - identify etc.
	bool atn = false;
	bool arbitrate = true;
	int dma = NO_DMA;
	uint32_t dma_addr = 0;
	int dma_count = 0;
	size_t din_max = 1 << 20;
	bool arm_early = false;               // arm the DMA receive right after the last CDB byte
	uint64_t dma_timeout = 40000000;
};

// full command through the phase loop (PIO, or DMA for the data phase)
static Res run(const Cmd &c) {
	Res r;
	r.sel = select_target(c.id, c.atn, c.arbitrate);
	if (!r.sel) return r;
	size_t ci = 0, di = 0, mi = 0;
	bool dma_done = false;
	for (int guard = 0; guard < 400000; guard++) {
		uint64_t t0 = cycle;
		bool req = false;
		ww(DMA_MODE, dma_dir | 0x88 | R_CSBSR);
		while (cycle - t0 < 8000000) {
			uint8_t cs = rw(DMA_DATA) & 0xFF;
			if (!(cs & CS_BSY)) { r.bus_free = true; return r; }
			if (cs & CS_REQ) { req = true; break; }
		}
		if (!req) { printf("  (REQ timeout)\n"); r.phases_err++; return r; }
		int ph = cur_phase();
		ncr_wr(R_TCR, ph);
		switch (ph) {
		case P_MO: {
			bool last = (mi + 1 >= c.msgs.size());
			uint8_t b = mi < c.msgs.size() ? c.msgs[mi] : 0x08;   // NOP
			mi++;
			pio_out(b, last ? 0 : ICR_ATN);
			break;
		}
		case P_CMD:
			if (ci >= c.cdb.size()) { r.phases_err++; pio_out(0); break; }
			pio_out(c.cdb[ci++]);
			if (ci == c.cdb.size() && c.arm_early && c.dma == DMA_IN && !dma_done) {
				// driver style: DMA armed for data in before the target moved on
				set_dma_addr(c.dma_addr);
				ww(DMA_MODE, 0x190); ww(DMA_MODE, 0x090);
				ww(DMA_DATA, c.dma_count);
				ncr_wr(R_TCR, P_DI);
				ncr_wr(R_MR, 0x02);
				ncr_wr(R_RPI, 0);
				ww(DMA_MODE, 0x000);
				uint64_t t1 = cycle;
				while (!dut->irq && cycle - t1 < c.dma_timeout) tick();
				r.dma_irq = dut->irq;
				ticks(320);                        // CPU interrupt latency (10 us)
				r.bsr_after_dma = ncr_rd(R_BSR);
				r.dma_end = get_dma_addr();
				ncr_wr(R_MR, 0);
				ncr_rd(R_RPI);
				dma_done = true;
				if (!r.dma_irq) return r;
			}
			break;
		case P_DO:
			if (c.dma == DMA_OUT && !dma_done) {
				set_dma_addr(c.dma_addr);
				ww(DMA_MODE, 0x090); ww(DMA_MODE, 0x190);
				ww(DMA_DATA, c.dma_count);
				dma_dir = 0x100;
				ncr_wr(R_ICR, ICR_DBUS);
				ncr_wr(R_MR, 0x02);                // DMA mode
				ncr_wr(R_BSR, 0);                  // start DMA send
				ww(DMA_MODE, 0x100);               // HDC, DMA on, RAM -> SCSI
				uint64_t t1 = cycle;
				while (!dut->irq && cycle - t1 < c.dma_timeout) tick();
				r.dma_irq = dut->irq;
				ticks(320);                        // CPU interrupt latency (10 us)
				r.bsr_after_dma = ncr_rd(R_BSR);
				r.dma_end = get_dma_addr();
				ncr_wr(R_MR, 0);
				ncr_wr(R_ICR, 0);
				ncr_rd(R_RPI);
				dma_done = true;
				dma_dir = 0;
				break;
			}
			pio_out(di < c.dout.size() ? c.dout[di] : 0);
			di++;
			break;
		case P_DI:
			if (c.dma == DMA_IN && !dma_done) {
				set_dma_addr(c.dma_addr);
				ww(DMA_MODE, 0x190); ww(DMA_MODE, 0x090);
				ww(DMA_DATA, c.dma_count);
				ncr_wr(R_MR, 0x02);                // DMA mode
				ncr_wr(R_RPI, 0);                  // start DMA initiator receive
				ww(DMA_MODE, 0x000);               // HDC, DMA on, SCSI -> RAM
				uint64_t t1 = cycle;
				while (!dut->irq && cycle - t1 < c.dma_timeout) tick();
				r.dma_irq = dut->irq;
				ticks(320);                        // CPU interrupt latency (10 us)
				r.bsr_after_dma = ncr_rd(R_BSR);
				r.dma_end = get_dma_addr();
				ncr_wr(R_MR, 0);
				ncr_rd(R_RPI);
				dma_done = true;
				if (!r.dma_irq) return r;          // caller handles a stopped transfer
				break;
			}
			{
				int b = pio_in();
				if (b < 0) { r.phases_err++; return r; }
				if (r.din.size() < c.din_max) r.din.push_back((uint8_t)b);
			}
			break;
		case P_ST: r.status = pio_in(); break;
		case P_MI: r.msg = pio_in(); break;
		default: r.phases_err++; return r;
		}
	}
	return r;
}

static Cmd cmd6(int id, uint8_t op, uint8_t b1, uint8_t b2, uint8_t b3, uint8_t b4, uint8_t b5 = 0) {
	Cmd c; c.id = id; c.cdb = { op, b1, b2, b3, b4, b5 }; return c;
}
static Cmd cmd10(int id, uint8_t op, uint8_t b1, uint32_t lba, uint16_t len, uint8_t b6 = 0, uint8_t b9 = 0) {
	Cmd c; c.id = id;
	c.cdb = { op, b1, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, b6,
	          (uint8_t)(len >> 8), (uint8_t)len, b9 };
	return c;
}

static void expect_good(const Res &r, const char *what) {
	char s[256];
	CHECK(r.sel, "%s: target answers selection", what);
	snprintf(s, sizeof s, "%s: status GOOD", what); CHECKEQ(r.status, 0x00, s);
	snprintf(s, sizeof s, "%s: message COMMAND COMPLETE", what); CHECKEQ(r.msg, 0x00, s);
	CHECK(r.bus_free && r.phases_err == 0, "%s: bus free at the end, no phase error", what);
}
static void expect_check(const Res &r, const char *what) {
	char s[256];
	CHECK(r.sel, "%s: target answers selection", what);
	snprintf(s, sizeof s, "%s: status CHECK CONDITION", what); CHECKEQ(r.status, 0x02, s);
	CHECK(r.bus_free && r.phases_err == 0, "%s: bus free at the end, no phase error", what);
}
// REQUEST SENSE (extended, 18 bytes): returns key << 8 | asc
static int sense(int id, uint8_t lun = 0) {
	Res r = run(cmd6(id, 0x03, lun << 5, 0, 0, 18));
	if (r.status != 0 || r.din.size() != 18) return -1;
	return ((r.din[2] & 0x0F) << 8) | r.din[12];
}
static std::string str(const std::vector<uint8_t> &d, int off, int n) {
	std::string s;
	for (int i = off; i < off + n && i < (int)d.size(); i++) s += (char)d[i];
	return s;
}
static uint32_t be32(const std::vector<uint8_t> &d, int o) { return (d[o] << 24) | (d[o + 1] << 16) | (d[o + 2] << 8) | d[o + 3]; }



// ---- EmuTOS bios/scsi.c Falcon path (faithful port; hz_200 -> cycles) ----
static uint8_t hostid_bit = 0x80;
static const uint64_t HZ = 32000000/200;
static uint64_t hz() { return cycle / HZ; }
static void fput(int r, uint16_t v) { ww(DMA_MODE, 0x80 | r); ww(DMA_DATA, v); }
static uint16_t fget(int r) { ww(DMA_MODE, 0x80 | r); return rw(DMA_DATA); }
static void fand(int r, uint16_t v) { uint16_t t = fget(r); fput(r, t & v); }
static void forr(int r, uint16_t v) { uint16_t t = fget(r); fput(r, t | v); }
enum { F_DATA=0x08, F_ICR=0x09, F_MODE=0x0a, F_TCR=0x0b, F_BUS=0x0c, F_SELEN=0x0c, F_DSTAT=0x0d, F_DSEND=0x0d, F_RESET=0x0f, F_INITRECV=0x0f };
static int e_wait_req(uint64_t to) {
	while (fget(F_DSTAT) & 0x08) { if (fget(F_BUS) & 0x20) break; if (hz() >= to) return -8; }
	if ((fget(F_DSTAT) & 0x08) == 0) return -100;   // PHASE_CHANGE
	return 0;
}
static int e_handshake(uint64_t to) { int ret = 0; forr(F_ICR, 0x11); while (fget(F_BUS) & 0x20) if (hz() >= to) { ret = -8; break; } fand(F_ICR, 0xef); return ret; }
static int e_send(uint8_t b, uint64_t to) { int r = e_wait_req(to); if (!r) { fput(F_DATA, b); r = e_handshake(to); } return r; }
static int e_recv(uint64_t to) { int r = e_wait_req(to); if (!r) { uint8_t c = fget(F_DATA); r = e_handshake(to); if (!r) r = c; } return r; }
static void e_out_phase(int p) { fput(F_TCR, p); forr(F_ICR, 1); fget(F_RESET); }
static void e_in_phase(int p) { fput(F_TCR, p); fand(F_ICR, 0xfe); fget(F_RESET); }
static int e_wait_pc(uint64_t to) { while (fget(F_DSTAT) & 0x08) if (hz() >= to) return -8; return 0; }
static const char *estage = ""; static int g_dma = 0;
static long e_command(int dev, std::vector<uint8_t> cdb, std::vector<uint8_t> &buf, size_t buflen) {
	uint64_t to; estage = "busfree";
	to = hz() + 200; while (fget(F_BUS) & 0x40) if (hz() >= to) return -1;
	fput(F_TCR, 0); fput(F_SELEN, 0); fput(F_MODE, 0);
	uint8_t temp; estage = "arbitrate";
	do {
		do {
			fput(F_ICR, 0); fput(F_DATA, hostid_bit); fput(F_ICR, 1); forr(F_MODE, 1);
			to = hz() + 2;
			while (!(fget(F_ICR) & 0x40)) if (hz() >= to) return -2;
			ticks(77);
		} while (fget(F_ICR) & 0x20);
		temp = fget(F_DATA); temp -= hostid_bit;
	} while ((temp > hostid_bit) || (fget(F_ICR) & 0x20));
	fput(F_ICR, 0x0c); ticks(40); fand(F_MODE, 0xfe);
	estage = "select";
	to = hz() + 50;
	forr(F_ICR, 2); fput(F_DATA, hostid_bit | (1 << dev)); forr(F_ICR, 1); ticks(3); fand(F_ICR, 0xf7); ticks(13);
	while (!(fget(F_BUS) & 0x40)) if (hz() >= to) return -3;
	fand(F_ICR, 0x02);
	e_in_phase(0);
	to = hz() + 200; estage = "first phase";
	if (e_wait_pc(to)) return -4;
	uint8_t next_msg = 0x80, msg_in = 0xff, status = 0xff; size_t ci = 0;
	for (;;) {
		int ph = (fget(F_BUS) >> 2) & 7, err = 0; to = hz() + 200;
		switch (ph) {
		case 2: estage = "command"; e_out_phase(2); do err = e_send(ci < cdb.size() ? cdb[ci++] : 0, to); while (!err); break;
		case 1: estage = "data in"; e_in_phase(1);
			if (g_dma) { forr(F_MODE, 2); set_dma_addr(0x20000); ww(DMA_MODE, 0x190); ticks(160); ww(DMA_MODE, 0x090); ticks(160);
				ww(DMA_DATA, (buflen + 511) / 512); fput(F_INITRECV, 0); ww(DMA_MODE, 0);
				while (!dut->irq) { tick(); if (hz() >= to) { err = -9; break; } }
				ticks(320); fget(F_RESET); fand(F_MODE, 0xfd); fput(F_ICR, 0);
				for (size_t i = 0; i < buflen; i++) buf.push_back(ram[0x20000 + i]); g_dma = 0; break; }
			for (;;) { int r = e_recv(to); if (r < 0) { err = r; break; } if (buf.size() < buflen) buf.push_back(r); } break;
		case 3: estage = "status"; e_in_phase(3); err = e_recv(to); if (err == -100) err = -5; if (err >= 0) { status = err; err = e_wait_pc(to); } break;
		case 6: estage = "msg out"; e_out_phase(6); err = e_wait_req(to);
			if (!err) { for (int i = 0; i < 3; i++) { fput(F_DATA, next_msg); fand(F_ICR, 0xfd); err = e_handshake(to); if (err < 0) break; err = e_wait_req(to); if (err < 0) break; } if (err >= 0) err = -8; } break;
		case 7: estage = "msg in"; e_in_phase(7); err = e_wait_req(to); if (err < 0) break; msg_in = fget(F_DATA); err = e_handshake(to); if (err < 0) break; err = e_wait_pc(to);
			if (!err || err == -100) { fget(F_RESET); fput(F_MODE, 0); fput(F_ICR, 0); return (msg_in << 8) | status; } break;
		default: return -6;
		}
		if (err == -100) err = 0;
		if (err) { printf("  EmuTOS: error %d in phase %d (%s)\n", err, ph, estage); return err; }
	}
}
static void emutos_probe(int dev) {
	std::vector<uint8_t> b;
	long r = e_command(dev, {0x12, 0, 0, 0, 36, 0}, b, 36);
	printf("  EmuTOS INQUIRY ID%d: ret %lx (stage %s) %zu bytes '%s'\n", dev, r, estage, b.size(), str(b, 8, 24).c_str());
	CHECK(r == 0 && b.size() == 36, "EmuTOS-style INQUIRY ID %d", dev);
	b.clear(); r = e_command(dev, {0x25, 0,0,0,0,0,0,0,0,0}, b, 8);
	printf("  EmuTOS READ CAPACITY ID%d: ret %lx, %zu bytes\n", dev, r, b.size());
	CHECK(r == 0 && b.size() == 8, "EmuTOS-style READ CAPACITY ID %d", dev);
	b.clear(); r = e_command(dev, {0x08, 0, 0, 0, 1, 0}, b, 512);
	CHECK(r == 0 && b.size() == 512 && b[0] == img[3][0], "EmuTOS-style READ(6) sector 0 PIO");
	for (int k = 0; k < 3; k++) { b.clear(); g_dma = 1; r = e_command(dev, {0x28,0,0,0,0,(uint8_t)k,0,0,1,0}, b, 512);
	  printf("  EmuTOS READ(10) LBA %d DMA: ret %lx stage %s\n", k, r, estage);
	  CHECK(r == 0 && b.size() == 512 && b[1] == img[3][k*512+1], "EmuTOS-style READ(10) DMA LBA %d", k); }
}
static uint64_t mount3(uint64_t size) {
	img[3].resize(size); for (uint64_t i = 0; i < size; i++) img[3][i] = (uint8_t)(i * 7 + (i >> 9));
	mnt_size = size; mnt_pulse = 8; ticks(4); mnt_size = 0; ticks(10); return size;
}
int main(int argc, char **argv) {
	Verilated::commandArgs(argc, argv);
	dut = new Vtb_mist_top;
	dut->reset = 1; ticks(20); dut->reset = 0; ticks(200);
	const uint64_t SZ = 128ull << 20;
	section("mount 128 MB image on MiST image 3 (SCSI 0)");
	mount3(SZ);
	section("TEST UNIT READY");
	Res r = run(cmd6(0, 0x00, 0, 0, 0, 0)); expect_good(r, "TUR");
	section("INQUIRY");
	r = run(cmd6(0, 0x12, 0, 0, 0, 36)); expect_good(r, "INQUIRY");
	printf("  INQUIRY %zu bytes: type %02x '%s'\n", r.din.size(), r.din.empty()?0xFF:r.din[0], str(r.din, 8, 24).c_str());
	section("READ CAPACITY");
	r = run(cmd10(0, 0x25, 0, 0, 0)); expect_good(r, "READ CAPACITY");
	if (r.din.size() == 8) printf("  capacity %u blocks of %u\n", be32(r.din, 0) + 1, be32(r.din, 4));
	section("READ(10) 2 blocks PIO");
	r = run(cmd10(0, 0x28, 0, 5, 2)); expect_good(r, "READ(10)");
	int bad = 0; for (int i = 0; i < 1024 && i < (int)r.din.size(); i++) if (r.din[i] != img[3][5 * 512 + i]) bad++;
	CHECK(r.din.size() == 1024 && bad == 0, "data (%zu bytes, %d bad)", r.din.size(), bad);
	section("READ(10) 8 blocks DMA");
	Cmd c = cmd10(0, 0x28, 0, 100, 8); c.dma = DMA_IN; c.dma_addr = 0x10000; c.dma_count = 8;
	r = run(c); expect_good(r, "READ(10) DMA");
	bad = 0; for (int i = 0; i < 4096; i++) if (ram[0x10000 + i] != img[3][100 * 512 + i]) bad++;
	CHECKEQ(bad, 0, "DMA data errors");
	section("EmuTOS Falcon SCSI path, ID 0..2");
	emutos_probe(0);
	{ std::vector<uint8_t> b; long r = e_command(1, {0x12,0,0,0,36,0}, b, 36); printf("  ID1 (no image): ret %ld stage %s\n", r, estage); }
	section("ID 2 (CD-ROM, no .ISO mounted): must not hang the bus");
	{ std::vector<uint8_t> b; long r = e_command(2, {0x12,0,0,0,36,0}, b, 36);
	  printf("  ID2 INQUIRY: ret %lx stage %s '%s'\n", r, estage, str(b, 8, 24).c_str());
	  CHECK(r >= 0 && b.size() == 36 && b[0] == 0x05, "CD-ROM built-in INQUIRY without medium");
	  b.clear(); r = e_command(2, {0x00,0,0,0,0,0}, b, 0);
	  printf("  ID2 TEST UNIT READY: ret %lx (status %02lx)\n", r, r & 0xFF);
	  CHECK(r >= 0 && (r & 0xFF) == 0x02, "CD-ROM without medium: CHECK CONDITION");
	  b.clear(); r = e_command(0, {0x12,0,0,0,36,0}, b, 36);
	  CHECK(r == 0 && b.size() == 36, "ID 0 still answers after the CD-ROM"); }
	printf("MiST requests: %llu, LBAs:", (unsigned long long)mist.reqs);
	for (size_t i = 0; i < mist.log.size() && i < 20; i++) printf(" %08x", mist.log[i]); printf("\n");
	printf("\n%d checks, %d failures\n%s\n", checks, fails, fails ? "FAIL" : "PASS");
	delete dut; return fails ? 1 : 0;
}
