// The Chameleon as the PC tool sees it: the whole chip with its boot ROM, the SDRAM, the PLL's movable clock and the USB micro, which takes the
// same 34-byte frames as the real one, here over a TCP connection. board/es.py --sim talks to it.
//
//   board port=5581 [window=N]     N: from this many clock steps off the middle on, reads come back wrong now and then (default 3)
//         [card=IMAGE] [kind=2|1|0] [delay=20] [access=200] [crc=N] [token=N] [dead=N]     an SD card (devices.h): kind, delay of its bits in ns, access time in us,
//                                  every Nth block hurt, every Nth block refused, no answer any more after N blocks
//         [keep=1] [cutwrite=N] [refuse=N] [forget=N] [garble=N] [stuck=N] [busy=US]     writing to the card (devices.h)
//         [clock=none|stopped|12h|SECONDS]     the clock chip (devices.h)
//         [sound=FILE]             what the two sound outputs give after a low-pass: 16 bits, stereo, CLK / 1024 Hz (97656)
//
// Extra frames for the simulation only (never sent to a real board): E0 = write a block straight into the memory chip (address, length, then the
// data), E1 = read one (address, length), E2 = state: time in us, picture count, SDRAM errors, LED, PLL position. E3 = buttons, E4 = joysticks (4 bytes) and keys (8 bytes),
// E5 = bytes from the PS/2 keyboard, E6 = mouse movement (x, y, buttons), E7 = state of card, PS/2 devices. CC0.
#include "Vchip.h"
#include "Vchip___024root.h"
#include "../../gfx/sim/sdram_model.h"
#include "devices.h"
#include <arpa/inet.h>
#include <cmath>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <map>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <unistd.h>
using namespace std;
int main(int argc, char **argv) {
	map<string, string> opt; for(int i = 1; i < argc; ++i) { string s = argv[i]; size_t e = s.find('='); opt[s.substr(0, e)] = s.substr(e + 1); }
	int port = opt.count("port") ? stoi(opt["port"]) : 5581, window = opt.count("window") ? stoi(opt["window"]) : 3; double tc = opt.count("cpu") ? 1000 / stod(opt["cpu"]) : 10;
	int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)); sockaddr_in sa{}; sa.sin_family = AF_INET; sa.sin_port = htons(port); if(bind(ls, (sockaddr *)&sa, sizeof(sa)) || listen(ls, 1)) { perror("port"); return 1; }
	SdramModel sd(7.5); for(auto &w : sd.m) w = uint16_t(rand()); PllModel pll; uint8_t *mem = reinterpret_cast<uint8_t *>(sd.m.data());
	Vchip t; t.clk = t.mclk = t.pclk = 0; t.arst = 1; t.sdi = 0; t.joy = 0xFFFFFFF; t.keys = ~0ull; t.btn = 0xFF; t.ps2i = 15; t.spi_miso = 1; t.usb_ck = 0; t.usb_rx = 1; t.usb_cts_n = 0; t.sim_rv = 0; t.locked = 0; t.pdone = 1; t.eval();
	SdModel card; RtcModel rtc; Ps2Model kbd(false), mouse(true); auto num = [&](const char *k, double d) { return opt.count(k) ? stod(opt[k]) : d; }; mouse.wheel = num("wheel", 0) != 0; if(opt.count("buttons")) t.btn = 255 - int(num("buttons", 0));
	for(auto &o : opt) card.option(o.first, o.second) || rtc.option(o.first, o.second);
	if(opt.count("card") && !card.open(opt["card"])) { perror("card"); return 1; } card.kind = num("kind", 2); card.delay = num("delay", 20); card.access = num("access", 200) * 1000; card.crcEvery = num("crc", 0); card.tokenEvery = num("token", 0); card.dead = num("dead", 0);
	FILE *snd = opt.count("sound") ? fopen(opt["sound"].c_str(), "wb") : nullptr; int64_t si[2][3] = {}, sc[2][3] = {}; int sn = 0;
	double now = 0, nc = 3, nm = 1.3, np = 2, nu = 5000; int uphase = 0; deque<int> tx; deque<int> rx; int rn = 0, rw = 0; long loops = 0, nk = 0; int cs = -1; string in; long pics = 0; bool ovs = false;
	auto send = [&](int w) { tx.push_back(0); for(int i = 0; i < 9; ++i) tx.push_back(w >> i & 1); tx.push_back(1); };
	auto address = [&](uint32_t a) { for(int i = 24; i >= 0; i -= 8) send(a >> i & 255); };
	auto reply = [&](const uint8_t *f, size_t n) { while(n) { ssize_t k = write(cs, f, n); if(k <= 0) { close(cs); cs = -1; in.clear(); return; } f += k; n -= k; } };
	uint8_t cur[34]; bool working = false; bool reading = false; bool named = false; uint32_t bulk = 0, bulkA = 0;
	printf("board: port %d, clock window +-%d steps\n", port, window - 1); fflush(stdout);
	for(;;) {
		// ---- the micro: one frame at a time, as fast as the serial line goes
		if(!working && !(loops++ & 63)) {
			if(cs < 0) { pollfd p{ls, POLLIN, 0}; if(poll(&p, 1, 0) > 0) { cs = accept(ls, nullptr, nullptr); setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)); fcntl(cs, F_SETFL, 0); } }
			else { pollfd p{cs, POLLIN, 0}; if(poll(&p, 1, 0) > 0) { char b[65536]; ssize_t k = read(cs, b, sizeof(b)); if(k <= 0) { close(cs); cs = -1; in.clear(); bulk = 0; } else in.append(b, k); } }
		}
		if(bulk && !in.empty()) { size_t k = min<size_t>(bulk, in.size()); memcpy(mem + bulkA, in.data(), k); bulkA += k; bulk -= k; in.erase(0, k); if(!bulk) reply(cur, 34); }
		if(!working && !bulk && in.size() >= 34) {
			memcpy(cur, in.data(), 34); in.erase(0, 34); uint32_t a; memcpy(&a, cur + 2, 4); uint32_t n; memcpy(&n, cur + 6, 4);
			switch(cur[0]) {
			case 0x00: cur[2] = 0; cur[3] = 0xB1; cur[4] = 0; reply(cur, 34); break;
			case 0xF0: cur[2] = card.img ? 0 : 1; cur[3] = 0x12; reply(cur, 34); break;                  // SD card in or not
			case 0x90: rx.clear(); send(0x102); address(a); send(0); send(0); send(32); reading = working = true; break;
			case 0x92: send(0x101); address(a); working = true; break;
			case 0x93: for(int i = 0; i < cur[1] && i < 32; ++i) send(cur[2 + i]); working = true; break;
			case 0x9F: send(0x100); working = true; break;
			case 0xE0: if(uint64_t(a) + n > mem - mem + (1u << 25)) { printf("block outside the memory\n"); return 1; } bulkA = a; bulk = n; if(!n) reply(cur, 34); break;
			case 0xE1: reply(mem + (a & 0x1FFFFFF), min<uint32_t>(n, (1u << 25) - (a & 0x1FFFFFF))); break;
			case 0xE2: { uint32_t v[7] = {uint32_t(now / 1000), uint32_t(pics), uint32_t(sd.errors), uint32_t(t.led), uint32_t(pll.pos), uint32_t(t.underrun), uint32_t(t.spi_cs)}; memcpy(cur + 2, v, sizeof(v)); reply(cur, 34); break; }
			case 0xE3: t.btn = cur[2]; reply(cur, 34); break;
			case 0xE4: { uint32_t j; uint64_t k; memcpy(&j, cur + 2, 4); memcpy(&k, cur + 6, 8); t.joy = j & 0xFFFFFFF; t.keys = k; reply(cur, 34); break; }
			case 0xE5: for(int i = 0; i < cur[1] && i < 32; ++i) kbd.key(cur[2 + i]); reply(cur, 34); break;
			case 0xE6: mouse.move(int8_t(cur[2]), int8_t(cur[3]), cur[4], cur[1] > 3 ? int8_t(cur[5]) : 0); reply(cur, 34); break;
			case 0xE7: { uint32_t v[8] = {uint32_t(card.bad), uint32_t(card.blocks), uint32_t(card.commands), uint32_t(card.minT * 10), uint32_t(mouse.bad + kbd.bad), uint32_t(mouse.got), uint32_t(mouse.on), uint32_t(kbd.got)}; memcpy(cur + 2, v, sizeof(v)); reply(cur, 34); break; }
			default: printf("the micro does not know command %02x\n", cur[0]); return 1;                // flash, reset, start: nothing in the tool may send these
			}
		}
		if(working && (reading ? rx.size() >= 32 : tx.empty())) { if(reading) { cur[0] = 0x80; cur[1] = 32; for(int i = 0; i < 32; ++i) { cur[2 + i] = uint8_t(rx.front()); rx.pop_front(); } } reading = working = false; reply(cur, 34); }
		// ---- the chip
		now = min(min(nc, nm), min(np, nu)); bool c = nc == now, m = nm == now, p = np == now;
		if((c && t.clk) || (m && t.mclk) || (p && t.pclk)) { if(c) t.clk = 0; if(m) t.mclk = 0; if(p) t.pclk = 0; t.eval(); }
		uint16_t q = 0;
		if(m) { nm += 7.5; ++nk; q = sd.edge(t.scs_n, t.sras_n, t.scas_n, t.swe_n, t.sba, t.sa, t.sdqm, t.sdo, t.soe != 0); if(abs(pll.pos) >= window && rand() % 5000 == 0) q ^= 1 << (rand() & 15); }
		if(p) np += 25; if(c) nc += tc;
		if(now == nu) { nu += 62.5; uphase ^= 1; t.usb_ck = uphase;
			if(!uphase) { if(!tx.empty()) { t.usb_rx = tx.front(); tx.pop_front(); } else t.usb_rx = 1; }
			else { int b = t.usb_tx; if(rn == 0) { if(!b) { rn = 1; rw = 0; } } else if(rn < 10) { rw |= b << (rn - 1); ++rn; } else { rn = 0; if(rw == 0x12A) { if(!named) send(0x119); named = true; } else if(rw >> 4 == 0x1F) { printf("the core asks for slot %d\n", rw & 15); return 2; } else rx.push_back(rw); } } }
		t.clk = c; t.mclk = m; t.pclk = p; t.arst = now < 300; t.eval(); if(m) t.sdi = q;
		if(c) { // the small devices: seen by the chip at its next clock
			if(t.spi_cs && t.spi_rtc) rtc.fault("selected together with the card"); t.spi_miso = card.edge(now, t.spi_cs, t.spi_clk, t.spi_mosi) & rtc.edge(now, t.spi_rtc, t.spi_clk, t.spi_mosi); t.ps2i = kbd.edge(now, t.ps2o & 3) | mouse.edge(now, t.ps2o >> 2 & 3) << 2;
			if(snd) { for(int k = 0; k < 2; ++k) { si[k][0] += k ? t.sr : t.sl; si[k][1] += si[k][0]; si[k][2] += si[k][1]; } if(++sn == 1024) { sn = 0; int16_t o[2]; for(int k = 0; k < 2; ++k) { int64_t x = si[k][2]; for(int i = 0; i < 3; ++i) { int64_t y = x - sc[k][i]; sc[k][i] = x; x = y; } o[k] = int16_t(max<int64_t>(-32768, min<int64_t>(32767, (x >> 14) - 32768))); } fwrite(o, 2, 2, snd); } }
		}
		if(p) { t.pdone = pll.edge(t.pstep, t.pup); t.locked = now > 200; if(t.vs && !ovs) ++pics; ovs = t.vs; }
	}
}
