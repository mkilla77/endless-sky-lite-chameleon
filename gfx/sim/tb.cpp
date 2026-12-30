// Test bench for the graphics blocks: three clocks, a checking SDRAM chip, scan-out always on, CPU traffic at measured rates. CC0.
// Usage: tb <render dir>|random [mclk=120] [clk=100] [cpu=1] [frames=n] [first=n] [frac=1] [seed=1] [out=dir] [ms=n]
#include "Vgfx_top.h"
#include "sdram_model.h"
#include "translate.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <unistd.h>
using namespace std;

static const uint32_t FB = 0, SHOW = 0x100000, PAL = 0x200000, STARS = 0x300000, CMDS = 0x380000, CPU = 0x400000, STORE = 0x600000, TEX = 0x800000, TOP = 0x2000000;

static vector<uint8_t> file(const string &p) { ifstream in(p, ios::binary); return vector<uint8_t>((istreambuf_iterator<char>(in)), istreambuf_iterator<char>()); }
static uint32_t le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
static uint32_t pattern(uint32_t a) { return a * 2654435761u ^ a >> 7; }

struct Bench {
	Vgfx_top t; SdramModel mem; double tm, tc, tp, nm, nc, np, now = 0; mt19937 rng; bool cpu; bool heavy = false, stop = false; int errors = 0; long mclks = 0, clks = 0;
	// CPU: 1 data lines, 2 code lines (with read-ahead), 3 stores of 1 or 2 words. The rates are those of sim/results/p90_* (CPU at full load); a request that
	// has to wait does not delay the next one's time, so the wanted MB/s are really reached. Mean time between requests in ns:
	double mean[3] = {}, next[3]; double sent[3] = {}, cpuT0 = 0; void rates(double d, double i, double s) { mean[0] = 32e3 / d; mean[1] = 32e3 / i; mean[2] = 4e3 * STLEN / s; }
	static constexpr double STLEN = 1.67; void traffic(const char *when) { double t = (now - cpuT0) / 1e3; printf("CPU traffic %s: D %.1f I %.1f stores %.1f = %.1f MB/s\n", when, sent[0] / t, sent[1] / t, sent[2] / t, (sent[0] + sent[1] + sent[2]) / t); } bool open[3] = {}; uint32_t adr[3]; bool wrap[3]; int len[3] = {8, 8, 1}, got[3] = {}; int64_t t0[3]; long n[3] = {}; double lat[3] = {}, latFirst[2] = {}; long maxLat[3] = {};
	map<uint32_t, uint32_t> shadow; vector<pair<uint32_t, uint32_t>> wbuf; int waiting = 0; long pix = 0, frames = 0, badpix = 0; bool sync = false; bool de0 = false; bool vs0 = false;
	Bench(double m, double c, unsigned seed, bool cpu) : mem(1000 / m), tm(1000 / m), tc(1000 / c), tp(25), rng(seed), cpu(cpu) {
		auto u = [&] { return uniform_real_distribution<double>(0, 1)(rng); }; nm = tm * u(); nc = tc * u(); np = tp * u();
		for(double &x : next) x = 1e18;
		for(uint32_t a = CPU; a < STORE; a += 4) mem.wr32(a, pattern(a));
		for(uint32_t a = 0; a < 960000; a += 2) mem.m[(SHOW + a) >> 1] = pattern(a) & 0x7FFF;
		t.rst = t.mrst = t.prst = 1; t.start = 0; t.cv = 0; t.cw = 4; t.cwrap = 0; t.curgent = 0; t.show = SHOW / 64; t.fb = FB; t.sdi = 0; t.clk = t.mclk = t.pclk = 0; t.eval();
	}
	void cpuStart() { cpuT0 = now; for(int i = 0; i < 3; ++i) next[i] = now + gap(i); }
	double gap(int i) { return heavy ? exponential_distribution<double>(1.0 / 60)(rng) : exponential_distribution<double>(1.0 / mean[i])(rng); }
	void fail(const char *s) { if(++errors <= 20) printf("error at %.0f ns: %s\n", now, s); }
	void present() {                                           // drive the CPU ports
		uint32_t a[3] = {adr[0], adr[1], adr[2]};
		uint8_t v = 0, w = 0; uint32_t l = 0; for(int i = 0; i < 3; ++i) { v |= (open[i] && got[i] < 0) << i; w |= wrap[i] << i; l |= uint32_t(len[i] - 1) << 4 * i; }
		t.cv = v; t.cwrap = w; t.cl = l; unsigned __int128 q = 0; for(int i = 2; i >= 0; --i) q = q << 23 | (a[i] >> 2); t.ca[0] = uint32_t(q); t.ca[1] = uint32_t(q >> 32); t.ca[2] = uint32_t(q >> 64);
	}
	vector<uint32_t> wdata; vector<int> wmask; size_t wi = 0;
	void mtick() {
		uint8_t ack = t.cack; bool pop = t.cwpop; bool dv = t.dv; uint32_t dd = t.dd; int dp = t.dport; bool dl = t.dlast;
		uint16_t q = mem.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe);
		t.mclk = 1; t.eval(); t.sdi = q; ++mclks;
		for(int i = 0; i < 3; ++i) {
			if(ack >> i & 1) { if(!open[i] || got[i] >= 0) fail("ack without a request"); got[i] = 0; }
			if(!stop && !open[i] && now >= next[i]) {
				open[i] = true; got[i] = -1; t0[i] = mclks; ++n[i]; if(!heavy) next[i] += gap(i);
				if(i < 2) { wrap[i] = heavy ? rng() & 1 : true; len[i] = wrap[i] ? 8 : 1 + rng() % 16; uint32_t b = CPU + (rng() % (STORE - CPU) & ~63); adr[i] = b + 4 * (wrap[i] ? rng() % 16 : rng() % (17 - len[i])); }
				else {
					wrap[i] = rng() & 1; len[2] = heavy ? 1 + rng() % 16 : 1 + (rng() % 100 < 67); uint32_t b = STORE + (rng() % (heavy ? 4096 : TEX - STORE) & ~63); adr[2] = b + 4 * (wrap[i] ? len[2] - 1 + rng() % (17 - len[2]) : rng() % (17 - len[2])); /* wrap: downwards */ wdata.clear(); wmask.clear(); wi = 0;
					for(int j = 0; j < len[2]; ++j) { uint32_t d = rng(); int m = rng() & 1 ? 15 : rng() & 15; wdata.push_back(d); wmask.push_back(m); uint32_t x = wrap[2] ? adr[2] - 4 * j : adr[2] + 4 * j, o = shadow.count(x) ? shadow[x] : 0, k = 0; for(int z = 0; z < 4; ++z) if(m >> z & 1) k |= 255u << 8 * z; shadow[x] = (o & ~k) | (d & k); }
				}
			}
		}
		if(pop) { if(++wi == wdata.size()) { double l = double(mclks - t0[2]); lat[2] += l; maxLat[2] = max(maxLat[2], long(l)); open[2] = false; sent[2] += 4 * len[2]; if(heavy) next[2] = now + gap(2); } }
		t.cwd = wi < wdata.size() ? wdata[wi] : 0xDEADBEEF; t.cwm = wi < wdata.size() ? wmask[wi] : 0;
		if(dv && dp >= 1 && dp <= 2) {
			int i = dp - 1; uint32_t w0 = adr[i] >> 2 & 15; int g = got[i]; uint32_t w = wrap[i] ? (w0 & 8) | (g < 4 ? (w0 & 4) | ((w0 + g) & 3) : (~w0 & 4) | (g & 3)) : w0 + g;
			if(!open[i] || g < 0) fail("data without a request");
			else {
				uint32_t want = pattern((adr[i] & ~63u) + 4 * w); if(dd != want) fail("wrong refill data"); if(dl != (g == len[i] - 1)) fail("last flag");
				if(g == 0) latFirst[i] += double(mclks - t0[i]);
				if(++got[i] == len[i]) { long l = long(mclks - t0[i]); lat[i] += l; maxLat[i] = max(maxLat[i], l); open[i] = false; sent[i] += 4 * len[i]; if(heavy) next[i] = now + gap(i); }
			}
		}
		present(); t.eval(); t.mclk = 0; t.eval();
	}
	void ptick() {
		t.pclk = 1; t.eval(); t.pclk = 0; t.eval();
		if(t.vs && !vs0) { if(sync && pix != 480000 && frames) fail("pixels per frame"); pix = 0; sync = true; ++frames; }
		vs0 = t.vs;
		if(t.de && sync) { if(t.rgb != (pattern(uint32_t(pix) * 2) & 0x7FFF)) { ++badpix; if(badpix <= 3) printf("scan-out: pixel %ld of frame %ld is %04x\n", pix, frames, t.rgb); } ++pix; }
	}
	void ctick() { t.clk = 1; t.eval(); t.clk = 0; t.eval(); ++clks; }
	void step() {                                              // the next clock edge of the three
		if(nm <= nc && nm <= np) { now = nm; mtick(); nm += tm; } else if(nc <= np) { now = nc; ctick(); nc += tc; } else { now = np; ptick(); np += tp; }
	}
	void until(double ns) { while(now < ns) step(); }
	void reset() { until(now + 500); t.rst = t.mrst = t.prst = 0; t.eval(); while(!t.ready) step(); until(now + 17e6 * 1.1); }
};

// Random pictures: every command, shape and corner case, far beyond what the stored frames contain.
struct Fuzz {
	mt19937 g; BlitRef::Tables t; vector<uint32_t> stars, cmd; bool all = false; double smooth = .5; int wide = 0; // all: also sprites whose coordinates do not fit in 32 bits; wide: how many there were
	int in(int a, int b) { return a + int(g() % uint32_t(b - a + 1)); }
	double u(double a, double b) { return uniform_real_distribution<double>(a, b)(g); }
	bool p(double x) { return u(0, 1) < x; }
	explicit Fuzz(unsigned seed) : g(seed) {
		for(int i = 0; i < 14; ++i) {
			BlitRef::Texture x; x.w = i == 0 ? 300 : p(.2) ? in(1, 9) : in(8, 160); x.h = i == 0 ? in(5, 40) : p(.2) ? in(1, 9) : in(8, 160); x.additive = p(.4); x.masked = p(.4); x.r = g(); x.g = g(); x.b = g();
			if(i == 0 || p(.6)) { x.data.resize(x.w * x.h); int kind = in(0, 2); for(auto &d : x.data) d = kind == 0 ? g() : kind == 1 ? (p(.5) ? 0 : g()) : (p(.8) ? 255 : g() & 127); }
			t.textures.push_back(x);
		}
		for(int i = 0; i < 4; ++i) { BlitRef::Swizzle z; z.identity = false; z.override = p(.5); for(auto &m : z.m) m = p(.5) ? 0 : in(-300, 300); t.swizzles.push_back(z); }
		stars.resize(3000); for(auto &x : stars) x = g() & 0x0FFFFFFF; t.stars = stars.data(); t.starCount = stars.size();
	}
	uint32_t colour() { int k = in(0, 5); uint32_t a = k == 0 ? 255 : k == 1 ? 0 : in(0, 255), c = a << 24; if(k == 2) return g(); for(int i = 0; i < 24; i += 8) c |= uint32_t(k == 1 ? in(0, 255) : in(0, a)) << i; return p(.03) ? 0 : c; }
	void push(initializer_list<uint32_t> l) { cmd.insert(cmd.end(), l); }
	static uint32_t xy(int x, int y) { return uint32_t(x & 0xFFFF) | uint32_t(y) << 16; }
	bool box(double xa, double ya, double xb, double yb, int &x0, int &y0, int &x1, int &y1) { x0 = max(0, int(floor(xa))); y0 = max(0, int(floor(ya))); x1 = int(ceil(xb)); y1 = int(ceil(yb)); return x1 > x0 && y1 > y0 && x0 < 800 && y0 < 600; }
	void sprite() {
		int mode = p(.55) ? 0 : in(1, 4), n = in(0, int(t.textures.size()) - 1); const auto &x = t.textures[n]; double w = mode == 3 ? 1 : x.w, h = mode == 3 ? 1 : x.h;
		double sw = p(.1) ? u(.5, 3) : u(2, 260), sh = p(.1) ? u(.5, 3) : u(2, 260), a = p(.3) ? in(0, 3) * M_PI / 2 : u(0, 6.29), cx = u(-60, 860), cy = u(-60, 660), c = cos(a), s = sin(a); // size on the screen, angle, centre
		double hx = (fabs(c) * sw + fabs(s) * sh) / 2, hy = (fabs(s) * sw + fabs(c) * sh) / 2; int x0, y0, x1, y1; double e = p(.2) ? u(-20, 20) : 0; if(!box(cx - hx - e, cy - hy - e, cx + hx + e, cy + hy + e, x0, y0, x1, y1)) return;
		double dudx = c * w / sw, dudy = s * w / sw, dvdx = -s * h / sh, dvdy = c * h / sh, U = w / 2 + (x0 + .5 - cx) * dudx + (y0 + .5 - cy) * dudy, V = h / 2 + (x0 + .5 - cx) * dvdx + (y0 + .5 - cy) * dvdy; if(p(.1)) { dudx = -dudx; U = w - U; dudy = -dudy; }
		auto f = [](double v) { return uint32_t(int32_t(llround(v * 65536))); }; double u0 = 0, u1 = w, v0 = 0, v1 = h; if(p(.2)) { u0 = u(0, w); u1 = u(u0, w); v0 = u(0, h); v1 = u(v0, h); }
		vector<uint32_t> q({2u | uint32_t(mode) << 8 | 17u << 16, uint32_t(n), 0, mode ? colour() : uint32_t(in(0, 4)), xy(x0, y0), xy(x1, y1), f(U), f(V), f(dudx), f(dvdx), f(dudy), f(dvdy), f(u0), f(u1), f(v0), f(v1), mode == 1 || p(.6) ? 256u : uint32_t(in(0, 256))});
		if((mode == 0 || mode == 2 || mode == 3) && p(smooth)) q[0] |= BlitRef::M_SMOOTH << 8;
		if(!Translate::fits(&q[0])) { ++wide; if(!all) return; } cmd.insert(cmd.end(), q.begin(), q.end());
	}
	void ring() {
		int mode = in(0, 2); double R = p(.2) ? u(.3, 4) : p(.1) ? u(100, 500) : u(4, 100), r = p(.1) ? 0 : max(0., R - (p(.5) ? u(.5, 3) : u(0, R))), cx = u(-80, 880), cy = u(-80, 680), a = u(0, 6.29), b = p(.2) ? a + u(-.1, .1) : u(0, 6.29); int x0, y0, x1, y1;
		if(!box(cx - R, cy - R, cx + R, cy + R, x0, y0, x1, y1)) return; if(p(.2)) { x0 += in(0, 9); x1 -= in(0, 9); if(x0 >= x1) return; }
		auto d = [](double v) { return uint32_t(int32_t(lround(v * 16384))); }; push({3u | uint32_t(mode) << 8 | 12u << 16, xy(x0, y0), xy(x1, y1), uint32_t(int32_t(lround(cx * 16))), uint32_t(int32_t(lround(cy * 16))), uint32_t(lround(R * R * 256)), uint32_t(lround(r * r * 256)), d(cos(a)), d(sin(a)), d(cos(b)), d(sin(b)), colour()});
		if(BlitRef::Edges::Fit(int(lround(R * 16))) && p(smooth)) { BlitRef::Edges e(int(lround(R * 16)), int(lround(r * 16))); uint32_t *q = cmd.data() + cmd.size() - 12; q[0] = (q[0] | BlitRef::M_SMOOTH << 8) + (1 << 16); q[5] = e.out; q[6] = e.in; cmd.push_back(e.how); }
	}
	const vector<uint32_t> &make() {
		cmd.clear(); if(p(.85)) push({1u | 4u << 16, 0, xy(800, 600), p(.9) ? colour() | 0xFF000000u : colour()});
		int n = p(.1) ? in(0, 3) : in(20, 160); bool param = false;
		while(n--) switch(in(0, 9)) {
			case 0: { int x0 = in(0, 799), y0 = in(0, 599); push({1u | 4u << 16, xy(x0, y0), xy(x0 + (p(.3) ? in(1, 3) : in(1, 200)), y0 + (p(.3) ? in(1, 3) : in(1, 60))), colour()}); break; }
			case 1: case 2: ring(); break;
			case 3: if(!param || p(.2)) { param = true; push({4u | 49u << 16}); vector<uint32_t> r(16); for(auto &x : r) { x = in(20000, 102445); cmd.push_back(x); } for(auto x : r) cmd.push_back(uint32_t((1ull << 32) / x)); for(int i = 0; i < 16; ++i) cmd.push_back(in(0, 255)); }
				push({5u | 6u << 16, uint32_t(in(0, 2999)), uint32_t(p(.3) ? in(0, 9) : in(0, 300)), uint32_t(in(-100, 700)) << 16 | (g() & 0xFFFF), uint32_t(in(-100, 500)) << 16 | (g() & 0xFFFF), uint32_t(p(.2) ? in(1, 2000) : in(2000, 200000))}); break;
			case 4: case 5: { const auto &x = t.textures[0]; int w = in(1, 40), cx = in(0, x.w - 1); push({6u | 5u << 16, 0, xy(cx, w), xy(in(-20, 810), 0) | uint32_t(in(-20, 610) & 0xFFFF) << 16, colour()}); break; }
			default: sprite();
		}
		return cmd;
	}
};

int main(int argc, char **argv) {
	string dir = argc > 1 ? argv[1] : "random"; map<string, double> o = {{"mclk", 120}, {"clk", 100}, {"cpu", 1}, {"frames", 100}, {"first", 0}, {"seed", 1}, {"ms", 20}, {"lazy", 1}, {"heavy", 0}, {"cmds", 0}, {"half", 0}, {"raw", 0}, {"all", 0}, {"dmb", 23.5}, {"imb", 23.2}, {"smb", 13.8}}; string outdir;
	for(int i = 2; i < argc; ++i) { string a = argv[i]; size_t e = a.find('='); if(a.substr(0, e) == "out") outdir = a.substr(e + 1); else o[a.substr(0, e)] = atof(a.c_str() + e + 1); }
	auto bp = make_unique<Bench>(o["mclk"], o["clk"], unsigned(o["seed"]), o["cpu"] != 0); Bench &b = *bp; b.rates(o["dmb"], o["imb"], o["smb"]); srand(unsigned(o["seed"]));
	int bad = 0;
	if(dir == "random") {
		b.reset(); b.heavy = true; b.cpuStart(); double t0 = b.now; long c0 = b.mclks, busy = b.mem.busy; b.until(t0 + o["ms"] * 1e6); b.stop = true; b.until(b.now + 3000);
		int wrong = 0; for(auto &x : b.shadow) { uint32_t w = b.mem.rd32(x.first); if(w != x.second) ++wrong; }
		printf("random: refills D %ld (%.1f clocks), I %ld (%.1f), writes %ld (%.1f), data pins busy %.1f %%, wrong words in memory %d\n", b.n[0], b.lat[0] / b.n[0], b.n[1], b.lat[1] / b.n[1], b.n[2], b.lat[2] / b.n[2], 100.0 * (b.mem.busy - busy) / (b.mclks - c0), wrong); bad += wrong;
	} else if(dir == "fuzz") {
		b.reset(); b.heavy = o["heavy"] != 0; if(b.cpu) b.cpuStart(); long words = 0, boxes = 0; int n = 0;
		for(unsigned s = o["raw"] ? unsigned(o["raw"]) : unsigned(o["seed"]) * 1000; n < o["frames"]; ++s) {
			Fuzz f(s); f.all = o["all"] != 0; Translate tr{f.t, [&](uint32_t a, uint8_t v) { b.mem.wr8(a, v); }, [&](uint32_t a, uint32_t v) { b.mem.wr32(a, v); }, PAL, STARS, TEX, TOP, STARS}; tr.strict = !f.all; for(size_t i = 0; i < f.stars.size(); ++i) b.mem.wr32(STARS + 4 * i, f.stars[i]);
			for(int k = 0; k < 8 && n < o["frames"]; ++k, ++n) {
				auto cmd = f.make(); if(o["cmds"] > 0) { size_t e = 0; for(int i = 0; i < o["cmds"] && e < cmd.size(); ++i) e += cmd[e] >> 16; cmd.resize(e); } vector<uint16_t> want(480000); BlitRef::Blitter ref(f.t); BlitRef::Stats st; for(int i = 0; i < 480000; ++i) b.mem.m[(FB >> 1) + i] = want[i] = b.rng() & 0x7FFF; // an old picture is there
				ref.Run(cmd.data(), cmd.size(), want.data(), st); tr.run(cmd.data(), cmd.size()); if(tr.out.size() * 4 > CPU - CMDS) { printf("command list too long\n"); return 1; } for(size_t i = 0; i < tr.out.size(); ++i) b.mem.wr32(CMDS + 4 * i, tr.out[i]);
				words += tr.out.size(); boxes += tr.boxes; tr.boxes = 0; double t0 = b.now; b.t.cmds = CMDS / 4; b.t.start = 1; { long c = b.clks; while(b.clks < c + 1) b.step(); } b.t.start = 0; b.t.eval(); while(b.t.busy && b.now < t0 + 300e6) b.step(); bool hang = b.t.busy; b.until(b.now + 1000);
				int diff = 0, fx = 0, fy = 0; for(int i = 0; i < 480000; ++i) if(b.mem.m[(FB >> 1) + i] != want[i] && !diff++) { fx = i % 800; fy = i / 800; }
				if(diff || hang) {
					printf("picture %d (seed %u, no. %d): %d different pixels, first %d,%d%s; sprites too wide so far: %d\n", n, s, k, diff, fx, fy, hang ? ", HANGS" : "", f.wide); { int c = 0; for(int i = 0; i < 480000 && c < 12; ++i) if(b.mem.m[(FB >> 1) + i] != want[i]) { printf("  %d,%d: %04x instead of %04x%s", i % 800, i / 800, b.mem.m[(FB >> 1) + i], want[i], ++c % 4 ? "" : "\n"); } printf("\n"); } if(++bad > 3 || hang) { printf("FAILED\n"); return 1; }
					// the first command after which that pixel differs
					vector<uint16_t> w2(480000); size_t len = cmd.size(), at = 0; uint16_t old = 0; for(size_t e = 0; e < len; e += cmd[e] >> 16) { fill(w2.begin(), w2.end(), 0); BlitRef::Blitter r2(f.t); r2.Run(cmd.data(), e + (cmd[e] >> 16), w2.data(), st); if(w2[fy * 800 + fx] != old) { at = e; old = w2[fy * 800 + fx]; printf("  drawn by command at word %zu: op %u mode %u:", e, cmd[e] & 255, cmd[e] >> 8 & 255); for(uint32_t q = 1; q < min(cmd[e] >> 16, 17u); ++q) printf(" %x", cmd[e + q]); printf("\n"); } } (void)at;
				}
			}
		}
		printf("fuzz: %d pictures, %ld boxes, %ld words, %d different\n", n, boxes, words, bad);
	} else {
		BlitRef::Tables tables; vector<uint32_t> stars; if(!BlitRef::LoadTables(dir, tables, stars)) { printf("no tables in %s\n", dir.c_str()); return 1; }
		for(size_t i = 0; i < stars.size(); ++i) b.mem.wr32(STARS + 4 * i, stars[i]); if(stars.size() * 4 > CMDS - STARS) { printf("too many stars\n"); return 1; }
		map<uint32_t, int> halved;
		Translate tr{tables, [&](uint32_t a, uint8_t v) { b.mem.wr8(a, v); }, [&](uint32_t a, uint32_t v) { b.mem.wr32(a, v); }, PAL, STARS, TEX, TOP, STARS};
		tr.lazy = o["lazy"] != 0; b.reset(); if(b.cpu) b.cpuStart();
		for(int f = int(o["first"]); f < o["first"] + o["frames"]; ++f) {
			char name[64]; snprintf(name, sizeof(name), "/frame_%05d", f); vector<uint8_t> cb = file(dir + name + ".cmd"), want = file(dir + name + ".bmp"); if(cb.empty()) break;
			vector<uint32_t> cmd(cb.size() / 4); for(size_t i = 0; i < cmd.size(); ++i) cmd[i] = le(&cb[4 * i]);
			if(o["half"]) {                                   // art stored at half size, as the game will keep it; the reference blitter draws the new picture
				vector<uint16_t> fb(480000); for(size_t e = 0; e < cmd.size(); e += cmd[e] >> 16) if((cmd[e] & 0xFFFF) == 2) {
					uint32_t *c = &cmd[e]; double a = int32_t(c[8]) / 65536., bb = int32_t(c[9]) / 65536., cc = int32_t(c[10]) / 65536., d = int32_t(c[11]) / 65536.; if(fabs(a * d - bb * cc) < 3.9) continue;
					int &h = halved[c[1]]; if(!h) { BlitRef::Texture t = tables.textures[c[1]]; if(!t.data.empty()) continue; t.w = (t.w + 1) / 2; t.h = (t.h + 1) / 2; tables.textures.push_back(t); h = int(tables.textures.size()) - 1; }
					c[1] = h; for(int i = 6; i < 12; ++i) c[i] = uint32_t(int32_t(c[i]) >> 1); for(int i = 12; i < 16; ++i) c[i] = uint32_t(int32_t(c[i]) / 2);
				}
				if(o["smooth"]) for(size_t e = 0; e < cmd.size(); e += cmd[e] >> 16) if((cmd[e] & 0xFFFF) == 2 || (cmd[e] & 0xFFFF) == 0x202 || (cmd[e] & 0xFFFF) == 0x302) cmd[e] |= BlitRef::M_SMOOTH << 8; // smooth=1 (with half=1)
				BlitRef::Blitter ref(tables); BlitRef::Stats st; ref.Run(cmd.data(), cmd.size(), fb.data(), st); string tmp = "/tmp/gfx/half_" + to_string(getpid()) + ".bmp"; BlitRef::WriteBmp(tmp, fb.data()); want = file(tmp); remove(tmp.c_str());
			}
			try { tr.run(cmd.data(), cmd.size()); } catch(exception &e) { printf("frame %d: %s\n", f, e.what()); return 1; }
			if(tr.out.size() * 4 > CPU - CMDS) { printf("command list too long\n"); return 1; }
			for(size_t i = 0; i < tr.out.size(); ++i) b.mem.wr32(CMDS + 4 * i, tr.out[i]);
			for(int i = 0; i < 480000; ++i) b.mem.m[(FB >> 1) + i] = 0;
			double t0 = b.now; long c0 = b.mclks, busy = b.mem.busy, n0[3] = {b.n[0], b.n[1], b.n[2]}; double l0[3] = {b.lat[0], b.lat[1], b.lat[2]}, lf0[2] = {b.latFirst[0], b.latFirst[1]};
			b.t.cmds = CMDS / 4; b.t.start = 1; { long c = b.clks; while(b.clks < c + 1) b.step(); } b.t.start = 0; b.t.eval();
			while(b.t.busy && b.now < t0 + 200e6) b.step();
			double ms = (b.now - t0) / 1e6; bool hang = b.t.busy; double util = 100.0 * (b.mem.busy - busy) / (b.mclks - c0); b.until(b.now + 1000);
			int diff = 0, fx = -1, fy = 0; size_t H = 54; vector<uint8_t> got(want.size());
			for(int y = 0; y < 600; ++y) for(int x = 0; x < 800; ++x) { uint16_t g = b.mem.m[(FB >> 1) + y * 800 + x]; const uint8_t *w = &want[H + 2 * ((599 - y) * 800 + x)]; if(g != (w[0] | w[1] << 8)) { if(!diff++) { fx = x; fy = y; } } }
			printf("frame %d: %5zu words, %6.2f ms, %d different pixels", f, tr.out.size(), ms, diff); if(diff) printf(" (first %d,%d: %04x)", fx, fy, b.mem.m[(FB >> 1) + fy * 800 + fx]);
			printf(", data pins %.0f %%", util);
			if(b.cpu) printf(", refill D %.1f (first word %.1f) I %.1f store %.1f clocks", (b.lat[0] - l0[0]) / (b.n[0] - n0[0]), (b.latFirst[0] - lf0[0]) / (b.n[0] - n0[0]), (b.lat[1] - l0[1]) / (b.n[1] - n0[1]), (b.lat[2] - l0[2]) / (b.n[2] - n0[2]));
			printf("%s\n", hang ? " HANGS" : ""); fflush(stdout); bad += diff != 0 || hang;
			if(!outdir.empty()) { vector<uint16_t> fb(480000); for(int i = 0; i < 480000; ++i) fb[i] = b.mem.m[(FB >> 1) + i]; BlitRef::WriteBmp(outdir + name + ".bmp", fb.data()); }
			if(hang) break;
		}
		if(b.cpu) {                                           // the same traffic while the blitter rests
			b.traffic("while drawing"); b.sent[0] = b.sent[1] = b.sent[2] = 0; b.cpuT0 = b.now;
			long n0[3] = {b.n[0], b.n[1], b.n[2]}; double l0[3] = {b.lat[0], b.lat[1], b.lat[2]}, lf0[2] = {b.latFirst[0], b.latFirst[1]}; b.until(b.now + 8e6);
			printf("blitter at rest: refill D %.1f (first word %.1f) I %.1f store %.1f clocks\n", (b.lat[0] - l0[0]) / (b.n[0] - n0[0]), (b.latFirst[0] - lf0[0]) / (b.n[0] - n0[0]), (b.lat[1] - l0[1]) / (b.n[1] - n0[1]), (b.lat[2] - l0[2]) / (b.n[2] - n0[2]));
		}
	}
	printf("SDRAM errors %d, longest time between refreshes %.2f us (mean %.2f), scan-out: %ld frames, %ld wrong pixels, ran dry: %s; other errors %d\n", b.mem.errors, b.mem.maxRefGap * b.tm / 1000, b.mem.refsDone ? b.mclks * b.tm / 1000 / b.mem.refsDone : 0.0, b.frames, b.badpix, b.t.underrun ? "YES" : "no", b.errors);
	bad += b.mem.errors + b.badpix + b.t.underrun + b.errors; printf("%s\n", bad ? "FAILED" : "passed"); return bad ? 1 : 0;
}
