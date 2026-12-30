// Models of what hangs on the chip's small lines: an SD card in SPI mode (from an image file), the clock chip and PS/2 devices. CC0.
// The card takes writes only inside the image's file ESLITE/SAVES.DAT without its first 8 sectors (soft/save.h); any other write command ends the run with code 3.
// One exception: the sector of the folder ESLITE with the file's own entry may be written if nothing but the entry's three dates (6 bytes) changes.
// What is written stays in this run's memory, or goes into the image file (keep = true, set before open).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
struct SdModel {
	// kind: 2 = SDHC, 1 = SDSC version 2, 0 = SDSC version 1. delay: ns from the falling clock to the new bit at the FPGA's register (card 14 ns at most, pins and board some more)
	uint8_t *img = nullptr; uint64_t size = 0; int kind = 2; double delay = 20, access = 200000, gap = 20000; int crcEvery = 0, tokenEvery = 0, dead = 0;
	bool idle = true, up = false, multi = false, crcOn = false, app = false, old = false, oldcs = false; int tries = 3, warm = 0, bits = 0; uint32_t in = 0; std::vector<uint8_t> cmd; std::deque<int> out; int cur = 0xFF, ob = 0; uint64_t next = 0; long blocks = 0, commands = 0, bad = 0;
	double tchange = 0, tr = -1e9, minT = 1e9, waitUntil = 0; int pin = 1, newpin = 1; bool pending = false;
	// Writing. busy: ns the card is busy after a block; cutAt: the power goes off in the middle of this written block (code 7); refuse, forget, garble: every so many blocks not taken,
	// hang: with every so many-th block the card loses its state, as after a dip of its supply: silent until CMD0. sulk: it answers this block with a write error and then refuses all until CMD0
	// slow: after this block the card is busy for 2.5 seconds, ten times as long as the rules allow; a restart in that time is a fault
	// other: in this block the card is taken out and another one put in: it must never get a write command. pull: from this block of all that are read on, the card is out for three seconds
	long hang = 0, sulk = 0, other = 0, pull = 0, slow = 0, once = 0; // once 1: hang and sulk happen only once
	// crash: in this written block the card's controller crashes: silent until CMD0, then it starts with a made-up serial number and size and refuses to read, as recorded on the board on
	// 2026-12-30 (board/results/l2_card_probe_2026-12-30.txt). reseat: so many ms later it is taken out for three seconds and works again. Until then a write command ends the simulation
	long crash = 0; double reseat = 0, back = 1e30; bool crashed = false;
	int lost = 0; bool swapped = false; double outUntil = 0;
	// (refuse, forget, garble:) taken but not stored, answered with "wrong checksum"; stuck: from this block on the card stays busy
	bool keep = false; double busy = 250000, busyUntil = 0; long written = 0, cutAt = 0, refuse = 0, forget = 0, garble = 0, stuck = 0, writeRuns = 0; int wst = 0; bool wmulti = false; uint64_t wnext = 0; std::vector<uint8_t> wbuf; std::vector<std::pair<uint32_t, uint32_t>> may; uint64_t entry = 0; long dated = 0; // entry: where the file's entry in the folder lies in the image
	uint32_t le(uint64_t at, int n) const { uint32_t v = 0; if(at + n <= size) while(n--) v = v << 8 | img[at + n]; return v; }
	void findSaves() { // the sectors of ESLITE/SAVES.DAT, found without the program's own code
		uint64_t b = le(510, 2) == 0xAA55 && le(0x1BE + 4, 1) == 12 ? le(0x1BE + 8, 4) : 0, p = b * 512; uint32_t per = le(p + 13, 1), ft = b + le(p + 14, 2), dat = ft + le(p + 16, 1) * le(p + 36, 4), c = le(p + 44, 4), len = 0; if(!per || le(p + 510, 2) != 0xAA55) return;
		for(const char *want : {"ESLITE     ", "SAVES   DAT"}) { uint32_t hit = 0; for(; c >= 2 && c < 0x0FFFFFF8 && !hit; c = le(ft * 512ull + c * 4ull, 4) & 0x0FFFFFFF) for(uint32_t e = 0; e < per * 16 && !hit; ++e) { uint64_t a = (dat + (c - 2ull) * per) * 512 + e * 32; if(a + 32 <= size && !memcmp(img + a, want, 11) && !(img[a + 11] & 8)) { hit = le(a + 20, 2) << 16 | le(a + 26, 2); len = le(a + 28, 4); entry = a; } } if(!hit) { entry = 0; return; } c = hit; }
		for(uint32_t s = 0, n = len / 512; s < n && c >= 2 && c < 0x0FFFFFF8; s += per, c = le(ft * 512ull + c * 4ull, 4) & 0x0FFFFFFF) for(uint32_t i = s < 8 ? 8 - s : 0; i < per && s + i < n; ++i) { uint32_t a = dat + (c - 2) * per + i; if(!may.empty() && may.back().first + may.back().second == a) ++may.back().second; else may.push_back({a, 1}); }
	}
	bool open(const std::string &f) { int d = ::open(f.c_str(), keep ? O_RDWR : O_RDONLY); struct stat s; if(d < 0 || fstat(d, &s)) return false; size = s.st_size; img = (uint8_t *)mmap(nullptr, size, PROT_READ | PROT_WRITE, keep ? MAP_SHARED : MAP_PRIVATE, d, 0); if(img == MAP_FAILED) return false; findSaves(); return true; }
	bool option(const std::string &a, const std::string &v) { // the simulators' options for writing: name without dashes
		if(a == "keep") keep = v != "0"; else if(a == "cutwrite") cutAt = stol(v); else if(a == "refuse") refuse = stol(v); else if(a == "forget") forget = stol(v); else if(a == "garble") garble = stol(v); else if(a == "stuck") stuck = stol(v); else if(a == "hang") hang = stol(v); else if(a == "sulk") sulk = stol(v); else if(a == "other") other = stol(v); else if(a == "pull") pull = stol(v); else if(a == "slow") slow = stol(v); else if(a == "once") once = stol(v); else if(a == "crash") crash = stol(v); else if(a == "reseat") reseat = stod(v); else if(a == "busy") busy = stod(v) * 1000; else return false; return true; }
	bool dates() const { // the block is the folder's sector, with new dates of the file and nothing else
		if(!entry || wnext != entry / 512) return false; for(int i = 0, e = entry % 512; i < 512; ++i) if(wbuf[i] != img[wnext * 512 + i] && !(i == e + 18 || i == e + 19 || (i >= e + 22 && i <= e + 25))) return false; return true;
	}
	void store(double now) { // a block has come
		++written; bool in = false; for(auto &m : may) if(wnext >= m.first && wnext - m.first < m.second) in = true; if(!in && dates()) { in = true; ++dated; } if(!in) { printf("SD card: A WRITE OUTSIDE THE FILE FOR SAVED GAMES, sector %llu\n", (unsigned long long)wnext); fflush(stdout); exit(3); }
		if(crash && written == crash) { crashed = true; lost = 1; if(reseat) back = now + reseat * 1e6; printf("SD card: its controller crashes in written block %ld\n", written); fflush(stdout); wst = 0; multi = single = false; out.clear(); return; }
		if((hang && written % hang == 0) || (sulk && written % sulk == 0) || (other && written == other)) { lost = sulk && written % sulk == 0 ? 2 : 1; if(other && written == other) { swapped = true; may.clear(); entry = 0; } if(once) hang = sulk = 0; printf("SD card: loses its state in written block %ld\n", written); fflush(stdout); wst = 0; multi = single = false; out.clear(); if(lost == 2) out.push_back(0xED); return; }
		uint8_t *to = img + wnext * 512; int say = 0xE5; if(crc16(wbuf.data(), 512) != (wbuf[512] << 8 | wbuf[513])) { fault("wrong checksum of a written block"); say = 0xEB; }
		if(cutAt && written == cutAt) { memcpy(to, wbuf.data(), 200); for(int i = 200; i < 300; ++i) to[i] = rand(); printf("SD card: THE POWER GOES OFF in the middle of written block %ld (sector %llu)\n", written, (unsigned long long)wnext); fflush(stdout); if(keep) msync(img, size, MS_SYNC); exit(7); }
		if(refuse && written % refuse == 0) say = 0xED; else if(garble && written % garble == 0) say = 0xEB; if(say == 0xE5) { if(!forget || written % forget) memcpy(to, wbuf.data(), 512); ++wnext; } out.push_back(say); busyUntil = stuck && written >= stuck ? 1e30 : slow && written == slow ? now + 2.5e9 : now + 8 * 40 + busy; wst = say == 0xE5 && wmulti ? 1 : wmulti ? 3 : 0;
	}
	bool take(uint8_t b, double now) { // a byte from the host; true: it belonged to a write
		if(wst == 2) { wbuf.push_back(b); if(wbuf.size() == 514) store(now); return true; }
		if(!wst) { if(now < busyUntil && b != 0xFF && cmd.empty()) fault("something sent while the card is busy"); return false; }
		if(!cmd.empty() || b >> 6 == 1) return false; if(b == 0xFF) return true; if(now < busyUntil) { fault("data while the card is busy"); return true; }
		if(wst == 1 && b == (wmulti ? 0xFC : 0xFE)) { wst = 2; wbuf.clear(); } else if(wst == 1 && wmulti && b == 0xFD) { wst = 0; out.push_back(0xFF); busyUntil = now + busy; } else fault("a wrong byte where a written block should start"); return true;
	}
	static int crc7(const uint8_t *p, int n) { int c = 0; while(n--) for(int i = 7, v = *p++; i >= 0; --i) { int x = (c >> 6 ^ v >> i) & 1; c = (c << 1 & 127) ^ (x ? 9 : 0); } return c << 1 | 1; }
	static int crc16(const uint8_t *p, int n) { int c = 0; while(n--) { c ^= *p++ << 8; for(int i = 0; i < 8; ++i) c = c & 0x8000 ? (c << 1 ^ 0x1021) & 0xFFFF : c << 1 & 0xFFFF; } return c; }
	void fault(const char *s) { ++bad; printf("SD card: %s\n", s); fflush(stdout); }
	void data(const uint8_t *p, int n, bool hurt) { std::vector<uint8_t> d(p, p + n); int c = crc16(p, n); if(hurt) d[rand() % n] ^= 1 << (rand() & 7); out.push_back(0xFE); for(int b : d) out.push_back(b); out.push_back(c >> 8); out.push_back(c & 255); }
	void block(double now) { // the next block is ready: it goes into the queue
		if(next * 512 + 512 > size) { out.push_back(0x08); multi = false; return; }
		if(pull && blocks == pull) { ++blocks; printf("SD card: taken out for three seconds\n"); fflush(stdout); lost = 1; outUntil = now + 3e9; multi = single = false; out.clear(); return; }
		++blocks; if(tokenEvery && blocks % tokenEvery == 0) { out.push_back(0x04); multi = false; return; }
		data(img + next * 512, 512, crcEvery && blocks % crcEvery == 0); ++next; waitUntil = now + gap;
	}
	bool single = false;
	void run(double now) {
		if(crashed && now >= back) { crashed = false; lost = 1; up = false; warm = 0; outUntil = now + 3e9; printf("SD card: taken out for three seconds after its crash\n"); fflush(stdout); }
		if(now < outUntil) { out.clear(); return; }
		if(lost) { if((cmd[0] & 63) != 0) { out.clear(); if(lost == 2) { out.push_back(0xFF); out.push_back(4); } return; } lost = 0; }
		int n = cmd[0] & 63; uint32_t a = cmd[1] << 24 | cmd[2] << 16 | cmd[3] << 8 | cmd[4]; ++commands; bool isApp = app; app = false;
		if((crcOn || n == 0 || n == 8) && crc7(cmd.data(), 5) != cmd[5]) { fault("wrong checksum of a command"); out.push_back(0xFF); out.push_back(idle ? 9 : 8); return; }
		if(((n == 24 || n == 25) && may.empty()) || n == 27 || n == 28 || n == 29 || (n >= 32 && n <= 38) || n == 42 || n == 56) { printf("SD card: A WRITE COMMAND (%d)\n", n); fflush(stdout); exit(3); }
		if(!up && !(n == 12)) { if(n != 0) fault("a command before CMD0"); if(warm < 74) fault("fewer than 74 clocks before CMD0"); }
		int r = idle ? 1 : 0; auto say = [&](int v) { out.push_back(0xFF); out.push_back(v); };
		if(!up && n == 12) return;
		if(n != 12) { out.clear(); } if(wst && n != 12) { fault("a command inside a write"); wst = 0; }
		if(crashed) switch(n) {
		case 9: case 10: { static const uint8_t made[2][16] = {{0x00, 0x4f, 0x00, 0x32, 0x1f, 0x59, 0x83, 0xcd, 0x76, 0xda, 0xff, 0xe7, 0x8a, 0x40, 0x00, 0x49}, {0x06, 0x00, 0x00, 0x31, 0x36, 0xff, 0xff, 0xff, 0xff, 0xff, 0x19, 0x5c, 0x49, 0x39, 0x34, 0xeb}};
			if(idle) say(5); else { say(0); out.push_back(0xFF); data(made[n - 9], 16, false); } return; }
		case 41: if(!isApp) { say(r | 4); return; } if(tries) --tries; else idle = false; say(idle ? 1 : 0); return;
		case 58: say(r); out.push_back(idle ? 0 : 0x80); out.push_back(0xFF); out.push_back(0x80); out.push_back(0); return;
		case 24: case 25: printf("SD card: A WRITE COMMAND to a crashed card\n"); fflush(stdout); exit(3);
		case 12: case 17: case 18: say(r | 4); return;
		}
		switch(n) {
		case 0: if(now < busyUntil && !lost) fault("started again in the middle of a write"); wst = 0; busyUntil = 0; idle = up = true; multi = single = crcOn = false; tries = crashed ? 375 : 3; say(1); break;
		case 8: if(!kind) { say(r | 4); break; } say(r); out.push_back(0); out.push_back(0); out.push_back(a >> 8 & 15); out.push_back(a & 255); break;
		case 9: case 10: { uint8_t d[16] = {}; if(n == 10) { const char *s = "\x03SDSIM16"; for(int i = 0; i < 8; ++i) d[i] = s[i]; d[8] = 0x10; d[13] = 1; d[14] = 0x9C; if(swapped) d[9] = 0x77; }
			else if(kind == 2) { uint32_t c = uint32_t(size >> 19) - 1; d[0] = 0x40; d[7] = c >> 16; d[8] = c >> 8; d[9] = c; }
			else { uint32_t c = uint32_t(size >> 18) - 1; d[5] = 9; d[6] = c >> 10 & 3; d[7] = c >> 2; d[8] = c << 6; d[9] = 3; d[10] = 0x80; } // blocks of 512, factor 512
			d[15] = crc7(d, 15); say(r); out.push_back(0xFF); data(d, 16, false); break; }
		case 24: case 25: if(idle) { say(r | 4); break; } if(kind != 2 && a % 512) { say(32); break; } wnext = kind == 2 ? a : a / 512; if(wnext * 512 >= size) { say(64); break; } if(now < busyUntil) fault("a write command while the card is busy"); say(r); wst = 1; wmulti = n == 25; multi = single = false; ++writeRuns; break;
		case 12: if(now < busyUntil && !lost) fault("a stop command while the card is busy"); if(wst) { wst = 0; out.clear(); out.push_back(0xFF); say(r); busyUntil = std::max(busyUntil, now + busy); break; } if(!multi && !single) { say(r); break; } out.clear(); multi = single = false; out.push_back(0x3F); say(r); for(int i = 0; i < 6; ++i) out.push_back(0); break;
		case 13: say(r); out.push_back(0); break;
		case 16: say(a == 512 ? r : r | 64); break;
		case 17: case 18: if(idle) { say(r | 4); break; } if(kind != 2 && a % 512) { say(32); break; } next = kind == 2 ? a : a / 512; if(next * 512 >= size) { say(64); break; } say(r); multi = n == 18; single = n == 17; waitUntil = now + access; break;
		case 41: if(!isApp) { say(r | 4); break; } if(kind == 2 && !(a >> 30 & 1)) { say(1); break; } if(tries) --tries; else idle = false; say(idle ? 1 : 0); break;
		case 55: app = true; say(r); break;
		case 58: say(r); out.push_back(idle ? 0 : kind == 2 ? 0xC0 : 0x80); out.push_back(0xFF); out.push_back(0x80); out.push_back(0); break;
		case 59: crcOn = a & 1; say(r); break;
		default: say(r | 4);
		}
	}
	// called with every clock of the chip; returns the card's data line
	int edge(double now, bool cs, bool clk, bool mosi) { // cs: selected
		if(!img || (dead && blocks >= dead)) return 1;
		if(clk && !old) {
			double T = now - tr; tr = now; if(T < minT) minT = T; if(idle && T < 2499) { static bool said; if(!said) fault("clock faster than 400 kHz before the card is ready"); said = true; } if(T < 39.9) { static bool said; if(!said) fault("clock faster than 25 MHz"); said = true; }
			if(!cs) { ++warm; bits = 0; cmd.clear(); }
			else { in = in << 1 | mosi; if(++bits == 8) { bits = 0; uint8_t b = in; if(take(b, now)) ; else if(!cmd.empty() || (b >> 6) == 1) { cmd.push_back(b); if(cmd.size() == 6) { run(now); cmd.clear(); } } } }
		}
		if(!clk && old && cs) {
			if(ob == 0) { if(out.empty() && (multi || single) && now >= waitUntil) { block(now); if(single) single = false; } if(out.empty()) cur = now < busyUntil ? 0 : 0xFF; else { cur = out.front(); out.pop_front(); } ob = 8; }
			--ob; newpin = cur >> ob & 1; pending = true; tchange = now + delay;
		}
		if(!cs && oldcs) { ob = 0; newpin = 1; pending = true; tchange = now + 10; }
		if(cs && !oldcs) { cur = 0xFF; ob = 7; bits = 0; cmd.clear(); } // the first bit is on the line before the first clock
		old = clk; oldcs = cs; if(pending && now + 8 >= tchange) { pin = newpin; pending = false; } return pin; // what the chip's next clock (10 ns later, 2 ns setup) will see
	}
};
// The clock chip, a PCF2123: SPI mode 0, selected when high, read with 90 + register, at most 5 MHz. A command that writes ends the run with code 3.
struct RtcModel {
	time_t base = 1798633496; bool there = true, stopped = false, half = false; long reads = 0, bad = 0; // 2026-12-30 12:24:56; stopped: its battery was empty; half: it counts 12 hours
	uint8_t reg[16] = {}; int n = 0, at = 0; bool sel = false;
	bool option(const std::string &a, const std::string &v) { // clock=none | stopped | 12h | seconds since 1970
		if(a != "clock") return false; if(v == "none") there = false; else if(v == "stopped") stopped = true; else if(v == "12h") half = true; else base = stol(v); return true;
	}
	void fault(const char *s) { ++bad; printf("clock chip: %s\n", s); fflush(stdout); }
	void select(bool on, double now) { // the time stands still while it is read
		if(on && !sel) { n = 0; time_t t = base + time_t(now / 1e9); tm d; gmtime_r(&t, &d); auto bcd = [](int v) { return uint8_t(v / 10 << 4 | v % 10); }; reg[0] = half ? 4 : 0; reg[2] = bcd(d.tm_sec) | (stopped ? 128 : 0); reg[3] = bcd(d.tm_min);
			reg[4] = half ? bcd((d.tm_hour + 11) % 12 + 1) | (d.tm_hour >= 12 ? 32 : 0) : bcd(d.tm_hour); reg[5] = bcd(d.tm_mday); reg[6] = d.tm_wday; reg[7] = bcd(d.tm_mon + 1); reg[8] = bcd(d.tm_year % 100); } sel = on;
	}
	int next() const { return n && there ? reg[at & 15] : 0xFF; } // the byte it will send
	void take(uint8_t v) { if(n++) ++at; else { if(!(v & 128)) { printf("clock chip: A WRITE COMMAND (%02x)\n", v); fflush(stdout); exit(3); } if((v & 0x70) != 0x10) fault("a wrong command"); at = v & 15; ++reads; } }
	// the same bit by bit: called with every clock of the chip, returns the data line
	bool old = false; int bits = 0, in = 0, cur = 0xFF, pin = 1; double tr = -1e9;
	int edge(double now, bool ce, bool clk, bool mosi) {
		if(ce != sel) { select(ce, now); bits = 0; pin = 1; cur = 0xFF; old = clk; if(!ce) return 1; } if(!ce) { old = clk; return 1; }
		if(clk && !old) { if(now - tr < 199.9) fault("clock faster than 5 MHz"); tr = now; in = (in << 1 | mosi) & 255; if(++bits == 8) { bits = 0; take(in); cur = next(); } }
		if(!clk && old) pin = cur >> (7 - bits) & 1;
		old = clk; return pin;
	}
};
// A PS/2 device: sends bytes, takes bytes from the host. Lines are open drain; the host's wishes arrive after 5 us (shift register on the board).
struct Ps2Model {
	bool mouse; double half; std::deque<int> q; int state = 0, bit = 0, word = 0; double t = 0; bool c = true, d = true; std::deque<std::pair<double, int>> lag; int h = 3, want = 3; bool on = false, wheel = false; int need = 0, last = 0, rate[3] = {0, 0, 0}, id = 0; long got = 0, bad = 0;
	Ps2Model(bool m, double halfUs = 30) : mouse(m), half(halfUs * 1000) { on = !m; }
	void key(int v) { if(on) q.push_back(v); }
	void move(int dx, int dy, int b, int dz = 0) { if(on) { q.push_back(8 | (b & 7) | (dx < 0) << 4 | (dy < 0) << 5); q.push_back(dx & 255); q.push_back(dy & 255); if(id == 3) q.push_back(dz & 255); } }
	void host(int v) { ++got; if(need) { --need; q.push_back(0xFA); if(last == 0xF3) { rate[0] = rate[1]; rate[1] = rate[2]; rate[2] = v; if(wheel && rate[0] == 200 && rate[1] == 100 && rate[2] == 80) id = 3; } return; } last = v; switch(v) { case 0xFF: id = 0; q.push_back(0xFA); q.push_back(0xAA); if(mouse) q.push_back(0); on = !mouse; break; case 0xF2: q.push_back(0xFA); q.push_back(id); break; case 0xF3: case 0xE8: case 0xED: q.push_back(0xFA); need = 1; break; case 0xF4: q.push_back(0xFA); on = true; break; case 0xF5: q.push_back(0xFA); on = false; break; default: q.push_back(0xFA); } }
	int edge(double now, int hostLines) { // bit 0 clock, bit 1 data (1 = released); returns the lines
		if(hostLines != want) { want = hostLines; lag.push_back({now + 5000, want}); }
		while(!lag.empty() && lag.front().first <= now) { h = lag.front().second; lag.pop_front(); }
		if(now >= t) switch(state) {
			case 0: if((h & 3) == 1) { state = 20; t = now + 50000; } else if((h & 3) == 3 && !q.empty()) { int v = q.front(); word = v << 1 | (__builtin_parity(v) ^ 1) << 9 | 1 << 10; bit = 0; state = 1; t = now; } break; // host holds data low with the clock free: it wants to send
			case 1: if(!(h & 1)) { state = 0; c = d = true; break; } d = word >> bit & 1; t = now + half / 2; state = 2; break;  // data first, then the falling clock
			case 2: c = false; t = now + half; state = 3; break;
			case 3: c = true; t = now + half / 2; if(++bit == 11) { q.pop_front(); d = true; state = 0; t = now + 4 * half; } else state = 1; break;
			case 20: bit = 0; word = 0; state = 21; t = now; break;
			case 21: c = false; t = now + half; state = 22; break;                                                   // the host changes its bit while the clock is low
			case 22: c = true; word |= (h >> 1 & 1) << bit; t = now + half; state = ++bit == 10 ? 23 : 21; break;                 // 8 bits, parity, stop
			case 23: d = false; t = now + half / 2; state = 24; break;
			case 24: c = false; t = now + half; state = 25; break;
			case 25: c = true; d = true; t = now + 6 * half; state = 0; { int v = word & 255; if(__builtin_parity(word & 511) != 1 || !(word >> 9 & 1)) { ++bad; printf("PS/2: a broken byte from the host: %03x\n", word); q.push_back(0xFE); } else host(v); } break;
		}
		return (c && (h & 1) ? 1 : 0) | (d && (h & 2) ? 2 : 0);
	}
};
