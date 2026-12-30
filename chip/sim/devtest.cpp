// The whole chip with its boot ROM: a program arrives over the USB link, the boot ROM starts it, it tries SPI, PS/2, timer, sound and
// the other registers (devprog.c), and the results are read back over the USB link.   devtest <program.bin>   CC0.
#include "Vchip.h"
#include "Vchip___024root.h"
#include "../../gfx/sim/sdram_model.h"
#include "devices.h"
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <string>
using namespace std;
static int bad = 0; static void check(const string &n, uint32_t got, uint32_t lo, uint32_t hi) { bool ok = got >= lo && got <= hi; bad += !ok; if(lo == hi) printf("%-34s %08x %s\n", n.c_str(), got, ok ? "ok" : ("WRONG, expected " + to_string(lo)).c_str()); else printf("%-34s %u %s (%u-%u)\n", n.c_str(), got, ok ? "ok" : "WRONG", lo, hi); }
int main(int, char **argv) {
	ifstream f(argv[1], ios::binary); vector<uint8_t> prog(istreambuf_iterator<char>(f), {}); SdramModel sd(7.5); for(uint32_t i = 0; i < 65536; ++i) sd.wr32(0x10000 + 4 * i, 0xDEADBEEF);
	Vchip t; t.clk = t.mclk = t.pclk = 0; t.arst = 1; t.sdi = 0; t.joy = 0xABCDEF1 & 0xFFFFFFF; t.keys = 0x123456789ABCDEF0ull; t.btn = 0x5A; t.ps2i = 15; t.spi_miso = 1; t.usb_ck = 0; t.usb_rx = 1; t.usb_cts_n = 0; t.sim_rv = 0; t.eval();
	double now = 0, nc = 3, nm = 1.3, np = 2, nu = 5000; int phase = 0; deque<int> tx; vector<int> rx; int rn = 0, rw = 0, mode = 0; double modeT = 0;
	auto send = [&](int w) { tx.push_back(0); for(int i = 0; i < 9; ++i) tx.push_back(w >> i & 1); tx.push_back(1); };
	// the micro: names the slot (ends "I am here"), writes the program ("ESGO" last), later reads the results
	auto address = [&](uint32_t a) { for(int i = 24; i >= 0; i -= 8) send(a >> i & 255); };
	send(0x100 | 0x10 | 9); send(0x101); address(0x10000); for(uint8_t b : prog) send(b); send(0x101); address(0xFF44); for(int i = 4; i < 8; ++i) send(prog[i]); for(int i = 0; i < 4; ++i) send(0); send(0x101); address(0xFF40); for(int i = 0; i < 4; ++i) send(prog[i]); send(0x100);
	PllModel pll; RtcModel rtc; double booted = 0; long both = 0;
	const size_t total = tx.size(); long ones[2] = {}, n = 0; double lev[2][2] = {}; int stage = 0; deque<pair<double, int>> ps; double nk = 1e12; int led = 0; int blink = 0; vector<uint8_t> dump; double started = 0;
	size_t kb = 0; vector<int> kbits; for(int b : {0x1C, 0xF0, 0x5A}) { kbits.push_back(0); int par = 1; for(int i = 0; i < 8; ++i) { kbits.push_back(b >> i & 1); par ^= b >> i & 1; } kbits.push_back(b == 0x5A ? !par : par); kbits.push_back(1); } // the last byte has a wrong parity bit
	while(now < 200e6 && mode < 3) {
		now = min(min(nc, nm), min(np, nu)); bool c = nc == now, m = nm == now, p = np == now; if((c && t.clk) || (m && t.mclk) || (p && t.pclk)) { if(c) t.clk = 0; if(m) t.mclk = 0; if(p) t.pclk = 0; t.eval(); }
		uint16_t q = 0; if(m) { nm += 7.5; q = sd.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe != 0); } if(p) np += 25; if(c) nc += 10;
		if(now == nu) { nu += 62.5; phase ^= 1; t.usb_ck = phase; // 8 MHz; data to the FPGA changes on the falling edge, data from it is taken on the rising edge
			if(!phase) { if(!tx.empty()) { t.usb_rx = tx.front(); tx.pop_front(); } else t.usb_rx = 1; }
			else { int b = t.usb_tx; if(rn == 0) { if(!b) { rn = 1; rw = 0; } } else if(rn < 10) { rw |= b << (rn - 1); ++rn; } else { rn = 0; if(!b) { ++bad; printf("stop bit missing\n"); } rx.push_back(rw); } } }
		if(c) { both += t.spi_cs && t.spi_rtc; t.spi_miso = t.spi_rtc ? rtc.edge(now, 1, t.spi_clk, t.spi_mosi) : (rtc.edge(now, 0, t.spi_clk, t.spi_mosi), t.spi_cs & 1 ? t.spi_mosi : 1); if(t.led != led) { led = t.led; ++blink; }
			if(getenv("TRACE") && t.rootp->chip__DOT__cpu__DOT__lastStageIsFiring) { static int k = 0; if(k++ < 60 || (now > started && started && now > started + 159.99e6)) printf("%.0f %08x %08x\n", now, t.rootp->chip__DOT__cpu__DOT__lastStagePc, t.rootp->chip__DOT__cpu__DOT__lastStageInstruction); }
			if(stage == 1 || stage == 2) { ones[0] += t.sl; ones[1] += t.sr; ++n; } }
		t.clk = c; t.mclk = m; t.pclk = p; t.arst = now < 300; t.eval(); if(p) { // PLL=long (default): the answer lasts 8 clocks; short: it is over before the next clock, as on the board; none: it never comes
			static const char *kind = getenv("PLL") ? getenv("PLL") : "long"; int was = pll.pos; bool d = pll.edge(t.pstep, t.pup);
			if(*kind == 'l') t.pdone = d; else { t.pdone = 1; if(*kind == 's' && pll.pos != was) { t.pdone = 0; t.eval(); t.pdone = 1; t.eval(); } } }
		t.locked = now > 200; if(m) t.sdi = q;
		if(mode == 0 && tx.empty()) { mode = 1; modeT = started = now; printf("program of %zu bytes sent in %.2f ms (%.0f KB/s)\n", prog.size(), now / 1e6, prog.size() / (now / 1e6)); }
		// keyboard: 12.5 kHz
		if(mode == 1 && now >= nk && kb < 2 * kbits.size()) { nk += 40e3; int d = kbits[kb / 2]; if(kb & 1) t.ps2i = 12 | d << 1; else t.ps2i = 13 | d << 1; ++kb; if(kb == 2 * kbits.size()) nk = now + 40e3; }
		else if(mode == 1 && now >= nk && kb == 2 * kbits.size()) t.ps2i = 15;
		if(mode == 1 && c) { uint32_t s = sd.rd32(0x20020), done = sd.rd32(0x20000); // looks into the memory chip only to know when to listen and when to read
			if(stage == 0 && s == 1) { stage = 1; ones[0] = ones[1] = n = 0; modeT = now; }
			if(stage == 1 && now > modeT + 300e3) { for(int i = 0; i < 2; ++i) lev[0][i] = (2. * ones[i] / n - 1) * 32768; stage = 9; }
			if(stage == 9 && now > modeT + 1500e3) { stage = 2; ones[0] = ones[1] = n = 0; }
			if(stage == 2 && now > modeT + 2500e3) { for(int i = 0; i < 2; ++i) lev[1][i] = (2. * ones[i] / n - 1) * 32768; stage = 3; }
			if(done == 0x600D600D && stage == 3) { mode = 2; rx.clear(); send(0x102); address(0x20000); send(0); send(0); send(104); }
			if(!booted && sd.rd32(0xFF04) == 0x544F4F42) { booted = now; printf("test picture written and compared after %.1f ms, wrong words %u\n", now / 1e6, sd.rd32(0xFF10)); if(sd.rd32(0xFF10)) ++bad; }
			if(booted && nk > 1e11 && !sd.rd32(0xFF04)) nk = now + 100e3; // the program runs
			if(now > started + 160e6) { printf("the program did not finish\n"); for(int i = 0; i < 24; ++i) printf("%08x%c", sd.rd32(0x20000 + 4 * i), i % 8 == 7 ? 10 : 32); for(int i = 0; i < 8; ++i) printf("%08x%c", sd.rd32(0x10000 + 4 * i), i % 8 == 7 ? 10 : 32); printf("LED changes %d\n", blink); ++bad; break; } }
		if(mode == 2 && rx.size() >= 104) mode = 3;
	}
	if(rx.size() < 104) { printf("only %zu bytes came back\n", rx.size()); return 1; }
	auto w = [&](int i) { return uint32_t(rx[4*i] | rx[4*i+1] << 8 | rx[4*i+2] << 16 | rx[4*i+3] << 24); };
	check("finished", w(0), 0x600D600D, 0x600D600D); check("magic", w(1), 0x45534C31, 0x45534C31); check("SPI 4 bytes", w(2), 0xA5C31E77, 0xA5C31E77); check("SPI 1 byte", w(3), 0x9B, 0x9B);
	uint32_t j = 0xABCDEF1; check("joysticks", w(4), (j & 127) | (j >> 7 & 127) << 8 | (j >> 14 & 127) << 16 | (j >> 21 & 127) << 24, (j & 127) | (j >> 7 & 127) << 8 | (j >> 14 & 127) << 16 | (j >> 21 & 127) << 24);
	check("keys low", w(5), 0x9ABCDEF0, 0x9ABCDEF0); check("keys high", w(6), 0x12345678, 0x12345678); check("buttons", w(7), 0x5A, 0x5A);
	check("keyboard byte 1", w(9), 0x11C, 0x11C); check("keyboard byte 2", w(10), 0x1F0, 0x1F0); check("keyboard byte 3, parity wrong", w(11), 0x35A, 0x35A); check("mouse, nothing", w(12), 0, 0xFF);
	check("5 timer ticks of 100 us", w(13), 400, 502); check("clocks in 50 us", w(14), 4890, 5110); check("two channels play", w(15) & 0xFFFF, 0x28, 0x28); check("later only the loop", w(16) & 0xFFFF, 0x08, 0x08);
	check("sum over 16 KB", w(18), 4096 * 4095 / 2, 4096 * 4095 / 2); check("LED register", w(20) & 0xFF, 5, 5); check("slot", w(20) >> 16, 0x19, 0x19);
	{ bool none = getenv("PLL") && *getenv("PLL") == 'n'; uint32_t a = none ? 0 : 3, e = none ? 0 : 0xFE; check("SDRAM clock, 3 steps later", w(21), a, a); check("then 5 earlier", w(22), e, e); } check("the PLL moved by", uint32_t(pll.pos), uint32_t(-2), uint32_t(-2)); check("build number", w(23), 0x26123001, 0xFFFFFFFF);
	check("clock chip, from the seconds on", w(24), 0x56241230, 0x56241230); check("clock chip, from register 0 on", w(25), 0x00005624, 0x00005624); check("times it was read", uint32_t(rtc.reads), 2, 2); check("together with the card", uint32_t(both + rtc.bad), 0, 0);
	printf("sound: with both %.0f / %.0f, loop alone %.0f / %.0f (expected 16000 / 4000)\n", lev[0][0], lev[0][1], lev[1][0], lev[1][1]); if(fabs(lev[1][0] - 16000) > 100 || fabs(lev[1][1] - 4000) > 100 || lev[0][1] < 5000) { ++bad; printf("WRONG sound\n"); }
	if(sd.errors) ++bad; printf("SDRAM errors %d, LED changes %d, underrun %d: %s\n", sd.errors, blink, t.underrun, bad ? "FAILED" : "passed"); return bad != 0;
}
