// Joint simulation: the game's firmware on the whole chip (chip/rtl/chip.sv: CPU, memory unit, blitter, scan-out, SDRAM controller) with a
// checking model of the SDRAM chip. Every picture the blitter draws is compared with the PC reference (BlitRef) of the same frame.
//
// Usage: tb <snapshot> syms=FILE [key=value ...]
//   ref=DIR first=N   folder with the reference's command lists (--render-commands); number of the first picture after the snapshot
//   steps=N frames=N  stop at the Nth STEP_BEGIN mark or after N pictures
//   out=FILE marks=FILE   the program's output; one line per MARK, as sim/tb.cpp writes them (sim/report.py)
//   cpu=MHz sdram=MHz     clocks (100, 133.333)      bmp=DIR   write the pictures that differ
//   last=FILE         the addresses of the last 65536 instructions, when the simulation ends
//   check=0               without the comparison of the pixels that leave the chip
// Or: tb - state=FILE [card=IMAGE] [frames=N]     a saved moment of the playable game (board/emu, emu --save): no reference files, no system calls; every list is also drawn by
//   the software blitter (board/emu/blit.h) with what lies in the memory, and compared. The card (devices.h) goes on with the image that the emulator had.
//   events=FILE       with state: what the PS/2 devices send, one per line: "<ms> key HEX" (one byte of the keyboard), "<ms> mouse DX DY BUTTONS" (a packet with a wheel);
//                     at the end the last lines of the game's log are shown
#include "Vchip.h"
#include "Vchip___024root.h"
#include "verilated.h"
#include "../../gfx/sim/sdram_model.h"
#include "../../eslite/port/include/BlitRef.h"
#include "stub.h"
#include "../../board/emu/blit.h"
#include "../../board/emu/state.h"
#include "../../eslite/port/include/hwmap.h"
#include "devices.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>
using namespace std;
#define R(n) root->chip__DOT__##n
#define CPU(n) root->chip__DOT__cpu__DOT__##n

static map<string, string> opt; static double num(const char *k, double d) { auto it = opt.find(k); return it == opt.end() ? d : atof(it->second.c_str()); }
static uint8_t *mem; static int failures = 0; static double now = 0;
static void fail(const string &s) { if(++failures <= 20) printf("%.0f ns: %s\n", now, s.c_str()); }
static uint32_t place(uint32_t a) { return (a >> 28) != 15 && a >> 25 ? 0x1FF0000 | (a & 0xFFFF) : a; } // as in chip.sv
template<class T> static T &M(uint32_t a) { return *reinterpret_cast<T *>(mem + (place(a) & 0x1FFFFFF)); }

// ---- loading, system calls (as in sim/tb.cpp)
static uint32_t brkNow, ioRegs[16]; static bool exited = false; static int exitCode = 0; static FILE *outFile; static const uint32_t SCREENS = 0x1D90000;
static void load(const string &path) {
	FILE *f = fopen(path.c_str(), "rb"); uint32_t h[6]; if(!f || fread(h, 4, 6, f) != 6 || h[0] != 0x50414E53) { perror(path.c_str()); exit(1); }
	for(uint32_t i = 0; i < h[5]; ++i) { uint32_t r[2]; if(fread(r, 4, 2, f) != 2 || fread(&M<uint8_t>(r[0]), 1, r[1], f) != r[1]) { fprintf(stderr, "short snapshot\n"); exit(1); } }
	brkNow = h[4]; if(brkNow > SCREENS) { printf("the heap reaches %08x, into the frame buffers\n", brkNow); exit(1); }
	memcpy(mem, stub_bin, stub_bin_len); uint32_t p[5] = {h[1], 0xF000, h[2], 1, h[3]}; memcpy(mem + 4, p, sizeof(p)); fclose(f);
}
static State state; static bool resumed = false;
static void loadState(const string &path) {
	FILE *f = fopen(path.c_str(), "rb"); if(!f || fread(&state, sizeof(state), 1, f) != 1 || memcmp(state.magic, "ESSTATE1", 8) || fread(mem, 1, 1u << 25, f) != 1u << 25) { printf("no saved state in %s\n", path.c_str()); exit(1); } fclose(f);
	memset(mem, 0, 0x1000); if(resume_bin_len > 0x400) exit(1); memcpy(mem, resume_bin, resume_bin_len); memcpy(mem + 0x400, state.x, 256); uint32_t t[11] = {state.pc, state.mstatus, state.mie, state.mtvec, state.mscratch, state.fcsr, state.draw, state.show, state.ien, state.ctl | 1, state.spi}; memcpy(mem + 0x500, t, sizeof(t)); resumed = true;
	soft::mem = mem; soft::fault = [](const char *w, uint32_t a, uint32_t b) { char c[160]; snprintf(c, sizeof(c), "%s %08x %08x", w, a, b); fail(c); };
}
static void syscallNow(uint32_t n) {
	const uint32_t *a = ioRegs; int32_t r = -38; bool wrote = false; auto ret = [](long v) { return static_cast<int32_t>(v < 0 ? -errno : v); };
	switch(n) {
	case 291: r = -2; break;
	case 64: r = a[0] == 1 || a[0] == 2 ? static_cast<int32_t>(fwrite(&M<uint8_t>(a[1]), 1, a[2], a[0] == 1 ? outFile : stderr)) : ret(write(a[0], &M<uint8_t>(a[1]), a[2])); break;
	case 56: r = ret(openat(AT_FDCWD, &M<char>(a[1]), O_RDONLY)); break;
	case 57: r = a[0] > 2 ? ret(close(a[0])) : 0; break;
	case 63: r = ret(read(a[0], &M<uint8_t>(a[1]), a[2])); wrote = true; break;
	case 62: { off_t o = lseek(a[0], static_cast<int64_t>(static_cast<uint64_t>(a[1]) << 32 | a[2]), a[4]); r = ret(o < 0 ? -1 : 0); M<int64_t>(a[3]) = o; wrote = true; break; }
	case 214: if(a[0]) brkNow = a[0]; r = brkNow; if(brkNow > SCREENS) fail("the heap grows into the frame buffers"); break;
	case 403: { uint64_t ns = static_cast<uint64_t>(now); M<int64_t>(a[1]) = ns / 1000000000; M<int32_t>(a[1] + 8) = ns % 1000000000; M<int32_t>(a[1] + 12) = 0; r = 0; wrote = true; break; }
	case 93: case 94: exited = true; exitCode = a[0]; r = 0; break;
	default: fail("system call " + to_string(n) + " is not supported"); if(n == 172 || n == 129) exited = true; break; // getpid, kill: abort()
	}
	ioRegs[8] = r; ioRegs[9] = wrote;
}

// ---- reference pictures
struct Reference {
	string dir; BlitRef::Tables tables; vector<uint32_t> stars;
	static vector<uint8_t> file(const string &p) { ifstream f(p, ios::binary); return vector<uint8_t>(istreambuf_iterator<char>(f), {}); }
	void open(const string &d) {
		dir = d; if(!BlitRef::LoadTables(dir, tables, stars)) { printf("no reference in %s\n", d.c_str()); exit(1); }
	}
	bool draw(int n, vector<uint16_t> &fb) { // every list begins with a full clear, so the picture before does not matter
		char name[32]; snprintf(name, sizeof(name), "/frame_%05d.cmd", n); vector<uint8_t> c = file(dir + name); if(c.empty()) return false;
		vector<uint32_t> cmd(c.size() / 4); memcpy(cmd.data(), c.data(), cmd.size() * 4); fb.assign(480000, 0); BlitRef::Blitter b(tables); BlitRef::Stats st; b.Run(cmd.data(), cmd.size(), fb.data(), st); return true;
	}
};

int main(int argc, char **argv) { soft::core = 0x26122901; /* the design under test can smooth */
	for(int i = 2; i < argc; ++i) { string s = argv[i]; size_t e = s.find('='); opt[s.substr(0, e)] = e == string::npos ? "1" : s.substr(e + 1); }
	const double tc = 1000 / num("cpu", 100), tm = 1000 / num("sdram", 133.3333333), tp = 25; SdramModel sd(tm); mem = reinterpret_cast<uint8_t *>(sd.m.data());
	if(opt.count("state")) loadState(opt["state"]); else load(argv[1]); outFile = opt.count("out") ? fopen(opt["out"].c_str(), "w") : stdout; FILE *marks = opt.count("marks") ? fopen(opt["marks"].c_str(), "w") : nullptr;
	map<string, uint32_t> sym; { ifstream f(opt["syms"]); string a, t, n; while(f >> a >> t >> n) sym[n] = stoul(a, nullptr, 16); }
	for(const char *n : {"hwRun", "hwTextures", "hwTextureCount", "hwPalettes", "hwPaletteCount"}) if(!sym.count(n) && !resumed) { printf("symbol %s is missing\n", n); return 1; }
	if(!resumed) M<uint32_t>(sym["hwRun"]) = 1;
	SdModel card; RtcModel rtc; Ps2Model kbd(false), mouse(true); for(auto &o : opt) card.option(o.first, o.second) || rtc.option(o.first, o.second); if(opt.count("card")) { if(!card.open(opt["card"])) return 1; card.up = true; card.idle = false; card.warm = 100; card.crcOn = state.crcOn; }
	struct Sent { double at; bool m; int a, b, c; }; deque<Sent> sent; if(opt.count("events")) { ifstream f(opt["events"]); for(string l; getline(f, l); ) { istringstream i(l); double at; string w; if(!(i >> at >> w)) continue; Sent e{at * 1e6, w == "mouse", 0, 0, 0}; if(e.m) i >> e.a >> e.b >> e.c; else i >> hex >> e.a; sent.push_back(e); } mouse.on = mouse.wheel = true; mouse.id = 3; }
	Reference ref; if(!resumed) ref.open(opt["ref"]); const int first = int(num("first", 0)), maxFrames = int(num("frames", 0)); const long maxSteps = long(num("steps", 0)); const bool check = num("check", 1) != 0;
	auto *t = new Vchip; auto *root = t->rootp; t->clk = t->mclk = t->pclk = 0; t->arst = 1; t->sdi = 0; t->joy = ~0u; t->keys = ~0ull; t->btn = 0xFF; t->ps2i = 15; t->spi_miso = 1; t->locked = 1; t->pdone = 1; t->usb_ck = 0; t->usb_rx = 1; t->usb_cts_n = 0; t->sim_rv = 0; t->eval();
	double nc = 3, nm = 1.3, np = 2; long clks = 0, insns = 0, loads = 0, stores = 0, nI = 0, nD = 0, calls = 0, handler = 0, storeStall = 0, steps = 0, lastRetire = 0; double latI = 0, latD = 0, latD1 = 0; long dT = 0, iT = 0; int dgot = 0; bool dio = false;
	// system calls: run a little after the call, when the last stores are in the memory chip
	int callIn = -1; uint32_t callNo = 0; int rdWait = -1; uint32_t rdA = 0;
	// pictures
	struct Frame { int n = 0; double start = 0, cpuEnd = 0, blitEnd = 0; }; vector<Frame> fr; vector<uint16_t> want[2], pix; pix.reserve(480000); bool wasBusy = false; int shown = -1, pending = -1; long badMem = 0, badScan = 0, scans = 0, compared = 0; uint32_t texDone = 0, palDone = 0; double lastFlip = 0; int flips = 0;
	long words[5] = {}; double sumBlit = 0, maxBlit = 0, sumCpu = 0, maxCpu = 0, maxPeriod = 0; long late = 0; double t0 = 0;
	auto report = [&](const Frame &f) {
		double b = (f.blitEnd - f.start) / 1e6, c = (f.cpuEnd - f.start) / 1e6; sumBlit += b; maxBlit = max(maxBlit, b); sumCpu += c; maxCpu = max(maxCpu, c); ++compared;
		printf("PICTURE %d: CPU %.2f ms, blitter %.2f ms\n", f.n, c, b); fflush(stdout);
	};
	vector<pair<uint32_t, uint64_t>> prof(opt.count("prof") ? 1 << 23 : 0);
	auto finish = [&]() {
		double ms = (now - t0) / 1e6; printf("END %.3f ms, clocks %ld, instructions %ld (CPI %.3f, with the waiting at the end of a picture), system calls %ld\n", now / 1e6, clks, insns, double(clks) / max(1L, insns), calls);
		printf("CACHE I refills %ld (mean %.1f clocks), D refills %ld (first word %.1f, all %.1f clocks)\n", nI, latI / max(1L, nI), nD, latD1 / max(1L, nD), latD / max(1L, nD));
		printf("MEMORY MB/s: scan-out %.1f, data %.1f, code %.1f, stores and extra %.1f, blitter %.1f; SDRAM busy %.1f %%, errors %d\n", words[0] * 4e-3 / ms, words[1] * 4e-3 / ms, words[2] * 4e-3 / ms, words[3] * 4e-3 / ms, words[4] * 4e-3 / ms, 100. * sd.busy / max<int64_t>(1, sd.k), sd.errors);
		printf("PICTURES %ld drawn: %ld with different pixels in memory; %ld scans of the screen, %ld of them different; scan-out %s\n", compared, badMem, scans, badScan, t->underrun ? "RAN DRY" : "never dry");
		if(compared) printf("TIME per picture (33.3 ms): CPU mean %.2f, longest %.2f ms; blitter mean %.2f, longest %.2f ms; longest time between pictures %.1f ms, %ld later than 40 ms\n", sumCpu / compared, maxCpu, sumBlit / compared, maxBlit, maxPeriod, late);
		if(opt.count("prof")) { FILE *f = fopen(opt["prof"].c_str(), "w"); for(size_t i = 0; i < prof.size(); ++i) if(prof[i].first) fprintf(f, "%zx %u %llu\n", i * 2, prof[i].first, (unsigned long long)prof[i].second); fclose(f); } // sim/where.py
		printf("RESULT %s\n", failures || badMem || badScan || sd.errors || t->underrun ? "FAILED" : "ok"); fflush(nullptr);
	};
	auto loadArt = [&]() { // what the SD card will do: textures and palettes that the firmware has given a place since the last picture
		for(uint32_t n = M<uint32_t>(sym["hwTextureCount"]); texDone < n; ++texDone) {
			const uint32_t *h = &M<uint32_t>(sym["hwTextures"] + 16 * texDone); uint32_t index = h[3] & 0xFFFF; bool cov = h[3] >> 16; if(index >= ref.tables.textures.size()) { fail("texture without a reference"); continue; }
			const BlitRef::Texture &x = ref.tables.textures[index]; if((h[1] & 0xFFFF) != x.w || h[1] >> 16 != x.h) fail("texture " + x.name + " has another size than the reference");
			uint32_t base = (h[0] & 0xFFFFF) * 32, across = h[0] >> 20; if(base + h[2] * 32 * x.frames > 0x1FF0000) fail("texture outside the memory for art");
			for(int f = 0; f < x.frames; ++f) for(int y = 0; y < x.h; ++y) for(int u = 0; u < x.w; ++u) {
				uint8_t v = x.data.empty() ? BlitRef::Synth(x, f, u, y) : x.data[(size_t(f) * x.h + y) * x.w + u]; if(cov) v = BlitRef::Cover(x, v);
				mem[base + (f * h[2] + (y / 4) * across + u / 8) * 32 + (y & 3) * 8 + (u & 7)] = v;
			}
		}
		for(uint32_t n = M<uint32_t>(sym["hwPaletteCount"]); palDone < n; ++palDone) {
			uint32_t k = M<uint32_t>(sym["hwPalettes"] + 4 * palDone), s = k >> 16; for(int i = 0; i < 256; ++i) M<uint32_t>(0x1F64C00 + 1024 * palDone + 4 * i) = BlitRef::Palette(ref.tables.textures[k & 0xFFFF], s ? &ref.tables.swizzles[s - 1] : nullptr, i);
		}
	};
	auto compareMem = [&](const Frame &f, uint32_t screen) {
		const uint16_t *p = &M<uint16_t>(screen); const vector<uint16_t> &w = want[(f.n - first) & 1]; long d = 0; int at = -1; for(int i = 0; i < 480000; ++i) if((p[i] ^ w[i]) & 0x7FFF) { if(at < 0) at = i; ++d; }
		if(d) { ++badMem; char s[160]; snprintf(s, sizeof(s), "picture %d: %ld pixels differ, first at %d,%d: %04x, reference %04x", f.n, d, at % 800, at / 800, p[at], w[at]); fail(s);
			if(opt.count("bmp")) { BlitRef::WriteBmp(opt["bmp"] + "/got_" + to_string(f.n) + ".bmp", p); BlitRef::WriteBmp(opt["bmp"] + "/want_" + to_string(f.n) + ".bmp", w.data()); } }
	};
	vector<uint32_t> last(65536); uint32_t lastN = 0; uint32_t screenNow = 0, blitList = 0, drawnTo = 0; int drawIn = 0; bool stop = false; if(resumed) screenNow = state.draw;
	while(!stop) {
		double next = min(nc, min(nm, np)); bool c = nc <= next + 1e-6, m = nm <= next + 1e-6, p = np <= next + 1e-6; now = next;
		// a clock that rises now must have been low before; the others fall together with this edge
		if((c && t->clk) || (m && t->mclk) || (p && t->pclk)) { if(c) t->clk = 0; if(m) t->mclk = 0; if(p) t->pclk = 0; t->eval(); }
		uint16_t q = 0; static bool continued = false; bool blitStart = false, showWrite = false;
		if(m) {
			nm += tm; if(t->soe != 0 && t->soe != 0xFFFF) fail("output enables differ"); q = sd.edge(t->scs_n, t->sras_n, t->scas_n, t->swe_n, t->sba, t->sa, t->sdqm, t->sdo, t->soe != 0);
			if(R(gfx__DOT__ack)) for(int i = 0; i < 5; ++i) if(R(gfx__DOT__ack) >> i & 1) words[i] += i == 0 ? 16 : i == 4 ? R(gfx__DOT__bl) + 1 : (R(cl) >> 4 * (i - 1) & 15) + 1;
			if(callIn > 0 && --callIn == 0) { syscallNow(callNo); callIn = -1; }
			if(R(flip) && pending >= 0) { double period = (now - lastFlip) / 1e6; if(++flips > 1) { maxPeriod = max(maxPeriod, period); if(period > 40) ++late; } lastFlip = now; shown = pending; pending = -1; }
		}
		if(p) {
			np += tp;
			if(t->de && check) { if(pix.size() < 480000) pix.push_back(t->rgb); }
			else if(!t->de && t->vs && !pix.empty()) {
				if(shown >= 0 && pix.size() == 480000) { ++scans; const vector<uint16_t> &w = want[(shown - first) & 1]; long d = 0; for(int i = 0; i < 480000; ++i) d += ((pix[i] ^ w[i]) & 0x7FFF) != 0; if(d) { ++badScan; fail("shown picture " + to_string(shown) + ": " + to_string(d) + " pixels differ"); } }
				pix.clear();
			}
		}
		if(c) {
			nc += tc; ++clks;
			if(R(dc_v) && R(dc_ready)) {
				uint32_t a = R(dc_a); bool io = a >> 28 == 15; if(!io && a >> 25) fail("address outside the memory");
				if(!R(dc_wr)) { dio = io; dT = clks; dgot = 0; if(!io) ++nD; }
			} else if(R(dc_v) && R(dc_wr)) ++storeStall;
			if(R(dr_v) && !dio) { if(!dgot++) latD1 += clks - dT; if(R(dr_last)) latD += clks - dT; }
			if(R(ic_v) && R(ic_ready)) { ++nI; iT = clks; }
			if(R(ir_v)) latI += (clks - iT) / 8.;
			if(R(io_v) && R(io_wr) && !(R(io_a) >> 19)) { if(resumed && R(io_a) == 0x1C && !continued) { continued = true; R(dev__DOT__pics) = state.pictures; R(dev__DOT__usec) = uint32_t(state.ns / 1000); } /* the last write of resume.S: the counters go on, too */ if(R(io_a) == 4) blitStart = true, blitList = R(io_d); if(R(io_a) == 12) showWrite = true; if(R(io_a) == 8) screenNow = R(io_d); }
			if(t->sim_v) { uint32_t a = t->sim_a & 0x3F; if(t->sim_wr) { ioRegs[a >> 2] = t->sim_d; if(a == 28) { ++calls; callNo = t->sim_d; callIn = 64; } } else { rdWait = 1; rdA = a; } }
			if(CPU(lastStageIsFiring)) {
				last[lastN++ & 65535] = CPU(lastStagePc); uint32_t pc = CPU(lastStagePc), in = CPU(lastStageInstruction);
				if(pc >= 0x10000 || resumed) {
					++insns; int op = in & 0x7F; if(op == 0x03 || op == 0x07) ++loads; else if(op == 0x23 || op == 0x27) ++stores;
					else if((in & 0xFFFFF) == 0x02013) {
						int id = in >> 20; if(marks) fprintf(marks, "M %d %ld %ld %ld %ld %ld %ld %.0f %.0f %.0f %ld %ld\n", id, insns, loads, stores, nI, nD, clks, now, latI, latD, storeStall, calls);
						if(id == 13 && !fr.empty()) fr.back().cpuEnd = now;
						if(id == 10 && maxSteps && ++steps > maxSteps) stop = true;
					}
				} else ++handler;
				if(!prof.empty() && pc < 0x1000000 && (!resumed || continued)) { auto &e = prof[pc >> 1]; ++e.first; e.second += clks - lastRetire; }
				lastRetire = clks;
			}
			if(clks - lastRetire > 100000) { char s[80]; snprintf(s, sizeof(s), "the CPU hangs after %08x", unsigned(CPU(lastStagePc))); fail(s); stop = true; }
			if(drawIn > 0 && --drawIn == 0) { vector<uint16_t> &w = want[(fr.back().n - first) & 1]; w.assign(480000, 0); soft::blit(blitList, w.data(), true); } // the last stores are in the memory chip now
			bool busy = R(bbusy); if(wasBusy && !busy && !fr.empty()) fr.back().blitEnd = now; wasBusy = busy;
			if(showWrite && !fr.empty()) pending = fr.back().n;
			if(blitStart) {
				if(!fr.empty()) { report(fr.back()); compareMem(fr.back(), drawnTo); if(maxFrames && int(fr.size()) >= maxFrames) stop = true; } else t0 = now, memset(words, 0, sizeof(words));
				drawnTo = screenNow; Frame f; f.n = first + int(fr.size()); f.start = now; fr.push_back(f); if(resumed) drawIn = 300; else { if(!ref.draw(f.n, want[(f.n - first) & 1])) { fail("no reference for picture " + to_string(f.n)); stop = true; } loadArt(); }
			}
			if(exited) stop = true;
		}
		// the edges
		t->clk = c; t->mclk = m; t->pclk = p; t->arst = now < 300; t->eval();
		if(m) t->sdi = q;
		if(c && resumed) { while(!sent.empty() && now >= sent.front().at) { const Sent &e = sent.front(); if(e.m) mouse.move(e.a, e.b, e.c); else kbd.key(e.a); sent.pop_front(); } t->spi_miso = (card.img ? card.edge(now, t->spi_cs, t->spi_clk, t->spi_mosi) : 1) & rtc.edge(now, t->spi_rtc, t->spi_clk, t->spi_mosi); t->ps2i = kbd.edge(now, t->ps2o & 3) | mouse.edge(now, t->ps2o >> 2 & 3) << 2; }
		if(c) { t->sim_rv = rdWait >= 0 && callIn < 0; if(t->sim_rv) { t->sim_q = ioRegs[rdA >> 2]; rdWait = -1; } } // inputs change after the edge
	}
	if(opt.count("last")) { ofstream f(opt["last"]); f << hex; for(int i = 0; i < 65536; ++i) f << last[(lastN + i) & 65535] << "\n"; }
	if(opt.count("events")) { const uint32_t end = M<uint32_t>(HW_LOG + 4), size = HW_LOGSIZE - 16; string l; for(uint32_t i = end > 900 ? end - 900 : 0; i != end; ++i) l += char(mem[HW_LOG + 16 + i % size]); printf("LOG ...%s\n%zu events left\n", l.c_str(), sent.size()); }
	finish(); (void)handler; return failures ? 1 : exitCode;
}
