// Stopping the CPU from the PC at any moment: it must always start again, and with right data (work container, stoptest.sh). stoptest [seed=1] [rounds=400]. CC0.
#include "Vchip.h"
#include "verilated.h"
#include "../../gfx/sim/sdram_model.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <vector>
using namespace std;
int main(int argc, char **argv) {
	int seed = 1, rounds = 400; for(int i = 2; i < argc; ++i) { sscanf(argv[i], "seed=%d", &seed); sscanf(argv[i], "rounds=%d", &rounds); } srand(seed);
	auto tp = make_unique<Vchip>(); Vchip &t = *tp; auto sp = make_unique<SdramModel>(7.5); SdramModel &sd = *sp; ifstream f(argv[1], ios::binary); vector<char> p((istreambuf_iterator<char>(f)), {});
	auto put = [&](uint32_t a, uint32_t v) { sd.wr32(a, v); }; auto value = [](uint32_t a) { return (a ^ a << 13) * 0x9E3779B1u; };
	p.resize((p.size() + 3) & ~size_t(3)); for(size_t i = 0; i < p.size(); i += 4) { uint32_t v; memcpy(&v, &p[i], 4); put(uint32_t(i), v); } for(uint32_t a = 0x100000; a < 0x140000; a += 4) put(a, value(a)); put(0x9000, 0);
	t.clk = t.mclk = t.pclk = 0; t.arst = 1; t.sdi = 0; t.joy = 0xFFFFFFF; t.keys = ~0ull; t.btn = 0xFF; t.ps2i = 15; t.spi_miso = 1; t.usb_ck = 0; t.usb_rx = 1; t.usb_cts_n = 0; t.sim_rv = 0; t.locked = 1; t.pdone = 1; t.eval();
	double now = 0, nc = 3, nm = 1, np = 7, nu = 10; bool phase = false; deque<int> tx; auto send = [&](int w) { tx.push_back(0); for(int i = 0; i < 9; ++i) tx.push_back(w >> i & 1); tx.push_back(1); };
	int st = 0, done = 0, hang = 0; double at = 0; double longest = 0; put(0x8000, 1); put(0x8004, rand()); put(0x8008, 0xFF); long tick = 0;
	while(done < rounds) {
		now = min(min(nc, nm), min(np, nu)); bool c = nc == now, m = nm == now, q = np == now;
		if((c && t.clk) || (m && t.mclk) || (q && t.pclk)) { if(c) t.clk = 0; if(m) t.mclk = 0; if(q) t.pclk = 0; t.eval(); }
		uint16_t d = 0; if(m) { nm += 7.5; d = sd.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe != 0); }
		if(c) nc += 10; if(q) np += 25; if(now == nu) { nu += 62.5; phase = !phase; t.usb_ck = phase; if(!phase) { if(!tx.empty()) { t.usb_rx = tx.front(); tx.pop_front(); } else t.usb_rx = 1; } }
		t.clk = c; t.mclk = m; t.pclk = q; t.arst = now < 300; t.eval(); if(m) t.sdi = d; t.clk = 0; t.mclk = 0; t.pclk = 0; t.eval();
		if(!c || (++tick & 7)) continue;
		if(st == 0) { if(sd.rd32(0x8000) == 0) { longest = max(longest, done ? now - at : 0); st = 1; at = now + 3000 + rand() % 30000; } else if(now > at + 300e3) { ++hang; printf("round %d: the CPU does not start again\n", done); break; } }
		else if(st == 1 && now > at) { send(0x101); send(0x80); send(0); send(0); send(0); send(rand() & 255); st = 2; at = now + 7 * 11 * 125 + (rand() % 3 ? rand() % 20000 : 0); } // stop
		else if(st == 2 && now > at && tx.empty()) { // the store buffer is empty by now or in the next round: 8000 is set only when the old program is quiet
			static int wait = 0; if(++wait < 30) continue; wait = 0; int k = rand() % 6; put(0x8000, 1); put(0x8004, rand()); put(0x8008, k == 0 ? 0x03 : k == 1 ? 0x18 | 3 << 8 : k == 2 ? 0x40 | 6 << 8 : k == 3 ? 0x20 | 5 << 8 : 0xFF); send(0x100); st = 0; at = now; ++done; }
	}
	int wrong = sd.rd32(0x9000); if(wrong) printf("wrong data: %d, the last at %x: %08x\n", wrong, sd.rd32(0x9004), sd.rd32(0x9008));
	bool bad = hang || wrong || sd.errors || t.underrun; printf("stop test: seed %d, %d stops, %d hangs, %d wrong loads, longest start %.1f us, SDRAM errors %d, underrun %d: %s\n", seed, done, hang, wrong, longest / 1000, sd.errors, t.underrun, bad ? "FAILED" : "passed"); return bad;
}
