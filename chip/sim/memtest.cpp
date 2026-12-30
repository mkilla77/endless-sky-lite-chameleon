// Random test of chip/rtl/cpumem.sv with the real SDRAM controller and a checking SDRAM model: loads, stores, code refills, the I/O bus and
// the extra port, against a plain memory. memtest seed=N ms=N [clk=100] [stores=50]   CC0.
#include "Vmemtop.h"
#include "../../gfx/sim/sdram_model.h"
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
using namespace std;
static uint32_t pat(uint32_t a) { return a * 2654435761u ^ a >> 7; }
int main(int argc, char **argv) {
	map<string, double> o = {{"seed", 1}, {"ms", 2}, {"clk", 100}, {"mclk", 133.3333}, {"stores", 50}, {"lines", 24}};
	for(int i = 1; i < argc; ++i) { string s = argv[i]; size_t e = s.find('='); o[s.substr(0, e)] = stod(s.substr(e + 1)); }
	Vmemtop t; SdramModel mem(1000 / o["mclk"]); mt19937 r{unsigned(o["seed"])}; vector<uint32_t> ref(1 << 23); for(uint32_t a = 0; a < 1 << 23; ++a) { ref[a] = pat(4 * a); mem.wr32(4 * a, ref[a]); }
	const double tc = 1000 / o["clk"], tm = 1000 / o["mclk"]; double nc = 0, nm = tm * (r() % 1000) / 1000., np = 3, now = 0; long clks = 0, bad = 0, n[8] = {}, words = 0, latD = 0, latI = 0, hang = 0; bool line2 = false;
	const uint32_t D = 0x100000, X = 0x300000, C = 0x500000; uint32_t lines = uint32_t(o["lines"]);  // data, extra port's data, code
	auto fail = [&](const char *s, uint32_t a, uint32_t got, uint32_t want) { if(++bad <= 10) printf("%.0f ns: %s at %06x: %08x, expected %08x\n", now, s, a, got, want); };
	struct Want { uint32_t a, d; bool last; }; deque<Want> dq, xq; deque<uint32_t> iq; bool dload = false; uint32_t dline = 0; long dT = 0, iT = 0; bool ib = false; uint32_t ia = C; bool boot = false; uint32_t ioreg[16] = {}; bool iord = false; int iodel = 0; uint32_t ioa = 0; bool xb = false; bool idle1 = false; uint32_t burst = 0, bdir = 4, ba = 0;
	long lastStoreAcc = 0; int storesOpen = 0; (void)lastStoreAcc; (void)storesOpen;
	t.clk = t.mclk = t.pclk = 0; t.rst = t.mrst = t.prst = 1; t.sdi = 0; t.dc_v = t.ic_v = t.x_v = t.io_rv = 0; t.boot = 0; t.eval();
	auto word = [](uint32_t w, int b) { return b < 4 ? (w & 4) | ((w + b) & 3) : (~w & 4) | (b & 3); };
	while(now < o["ms"] * 1e6 && hang < 20000 && clks - dT < 20000) {
		now = min(nc, min(nm, np));
		if(now == nm) { nm += tm; uint16_t q = mem.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe != 0); if(t.soe != 0 && t.soe != 0xFFFF) fail("output enables differ", 0, t.soe, 0); t.mclk = 1; t.eval(); t.sdi = q; t.mrst = now < 200; t.eval(); t.mclk = 0; t.eval(); }
		else if(now == np) { np += 25; t.pclk = 1; t.eval(); t.prst = now < 200; t.pclk = 0; t.eval(); }
		else {
			nc += tc; ++clks; ++hang; t.eval();
			// what the unit does at this edge
			bool dacc = t.dc_v && t.dc_ready, iacc = t.ic_v && t.ic_ready, xack = t.x_ack && t.x_v;
			if(!dload) dT = clks;
			if(t.io_v) { if(!idle1 && t.io_wr) fail("I/O write before the stores", t.io_a, 0, 0); if(t.io_wr) ioreg[t.io_a >> 2 & 15] = t.io_d; else { iord = true; iodel = 1 + r() % 4; ioa = t.io_a; } } // before "dacc": a read taken over in this clock already sees this write
			if(dacc) {
				hang = 0; uint32_t a = t.dc_a;
				if(a >> 28 == 0xF) { ++n[2]; if(!t.dc_wr) { dq.push_back({a, ioreg[a >> 2 & 15], true}); dload = true; dline = ~0u; dT = clks; } }
				else if(t.dc_wr) { ++n[1]; uint32_t &w = ref[a >> 2], k = 0; for(int b = 0; b < 4; ++b) if(t.dc_m >> b & 1) k |= 255u << 8 * b; w = (w & ~k) | (t.dc_d & k); }
				else { ++n[0]; dload = true; dline = a >> 5; dT = clks; if(t.dc_line) for(int b = 0; b < 8; ++b) { uint32_t x = (a & ~31u) + 4 * word(a >> 2 & 7, b); dq.push_back({x, ref[x >> 2], b == 7}); } else dq.push_back({a, ref[a >> 2], true}); }
			}
			if(iacc) { ++n[3]; ib = true; iT = clks; for(int b = 0; b < 8; ++b) { uint32_t x = (t.ic_a & ~31u) + 4 * b; iq.push_back(boot && x < 8192 ? (0xB4B4B400u | (x >> 2 & 511)) * 2654435761u : ref[x >> 2]); } }
			if(t.dr_v && now > 2000) { hang = 0; if(dq.empty()) fail("load data nobody asked for", 0, t.dr_d, 0); else { Want w = dq.front(); dq.pop_front(); ++words; if(t.dr_d != w.d) fail("load", w.a, t.dr_d, w.d); if(t.dr_last != w.last) fail("last flag", w.a, t.dr_last, w.last); if(w.last) { dload = false; latD += clks - dT; } } }
			if(t.ir_v) { hang = 0; if(iq.empty()) fail("code nobody asked for", 0, t.ir_d, 0); else { ++words; if(t.ir_d != iq.front()) fail("code", ia, t.ir_d, iq.front()); iq.pop_front(); if(iq.empty()) { ib = false; latI += clks - iT; } } }
			if(xack) { ++n[4]; if(t.x_wr) { uint32_t &w = ref[t.x_a], k = 0; for(int b = 0; b < 4; ++b) if(t.x_m >> b & 1) k |= 255u << 8 * b; w = (w & ~k) | (t.x_d & k); xb = false; } else for(int b = 0; b < (t.x_line ? 8 : 1); ++b) xq.push_back({(t.x_a + b) * 4, ref[t.x_a + b], b == (t.x_line ? 7 : 0)}); }
			if(t.x_rv) { if(xq.empty()) fail("extra data nobody asked for", 0, t.x_q, 0); else { Want w = xq.front(); xq.pop_front(); if(t.x_q != w.d) fail("extra port", w.a, t.x_q, w.d); if(w.last) xb = false; } }
			idle1 = t.idle; t.clk = 1; t.eval();
			t.rst = now < 200; bool go = t.ready && now > 2000;
			// new requests
			if(dacc) t.dc_v = 0;
			if(!t.dc_v && go) {
				if(burst) { --burst; ba += bdir; if(dload && ba >> 5 == dline) burst = 0; else { t.dc_v = 1; t.dc_wr = 1; t.dc_a = ba; t.dc_d = r(); t.dc_m = 15; t.dc_line = 0; } }
				if(!t.dc_v && r() % 3 == 0) {
					uint32_t a = D + (r() % lines) * 32 + (r() % 8) * 4; int k = r() % 100;
					if(k < 2) { t.dc_v = !dload; t.dc_wr = r() & 1; t.dc_a = 0xF0000000 | (r() % 16) * 4; t.dc_d = r(); t.dc_m = 15; t.dc_line = 0; }
					else if(k < o["stores"]) { if(!(dload && a >> 5 == dline)) { t.dc_v = 1; t.dc_wr = 1; t.dc_a = a; t.dc_d = r(); t.dc_m = r() & 1 ? 15 : 1 + r() % 15; t.dc_line = 0; if(r() % 4 == 0) { burst = r() % 24; bdir = r() % 3 ? 4 : -4; ba = a; } } }
					else if(!dload) { t.dc_v = 1; t.dc_wr = 0; t.dc_a = a; t.dc_line = r() % 8 != 0; }
				}
			}
			if(iacc) t.ic_v = 0;
			if(!t.ic_v && !ib && go && r() % 4 == 0) { if(r() % 3) ia += 32; else ia = C + (r() % 4096) * 32; if(boot && r() % 2) ia = r() % 256 * 32; if(!boot && ia < 8192) ia = C; if(r() % 500 == 0) boot = !boot; t.boot = boot; if(boot && ia >= 8192 && ia < C) ia = C; t.ic_v = 1; t.ic_a = ia; }
			if(xack) t.x_v = 0;
			if(!t.x_v && !xb && go && r() % 40 == 0) { xb = true; t.x_v = 1; t.x_wr = r() & 1; t.x_line = !t.x_wr && r() & 1; t.x_a = (X + (r() % 8) * 32 + (t.x_line ? 0 : (r() % 8) * 4)) >> 2; t.x_d = r(); t.x_m = 1 + r() % 15; }
			t.io_rv = 0; if(iord && --iodel == 0) { iord = false; t.io_rv = 1; t.io_q = ioreg[ioa >> 2 & 15]; }
			t.eval(); t.clk = 0; t.eval();
		}
	}
	if(hang >= 20000 || clks - dT >= 20000) { ++bad; printf("HANG\n"); }
	// let the stores drain, then compare all memory that could be written
	for(int i = 0; i < 4000; ++i) { uint16_t q = mem.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe != 0); t.dc_v = t.ic_v = t.x_v = 0; t.mclk = t.clk = 1; t.eval(); t.sdi = q; t.eval(); t.mclk = t.clk = 0; t.eval(); }
	long wrong = 0; for(uint32_t a = D - 256; a < X + 1024; a += 4) if(mem.rd32(a) != ref[a >> 2]) { ++wrong; if(wrong <= 3) fail("memory", a, mem.rd32(a), ref[a >> 2]); }
	printf("seed %.0f: loads %ld stores %ld io %ld code %ld extra %ld; %ld words checked, %ld errors, %ld memory words differ, %d SDRAM errors, underrun %d; mean refill D %.1f I %.1f clocks\n", o["seed"], n[0], n[1], n[2], n[3], n[4], words, bad, wrong, mem.errors, t.underrun, double(latD) / max(1L, n[0]), double(latI) / max(1L, n[3]));
	return bad || wrong || mem.errors;
}
