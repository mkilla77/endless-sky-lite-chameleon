// The ES-lite core on the PC, fast and not cycle-exact (3-5 times faster than the real chip): the processor (cpu.h), the registers of chip/rtl/io.sv, the card and
// PS/2 models of chip/sim/devices.h and a blitter written from the comment in gfx/rtl/blitter.sv. For long runs of the playable game; the exact chip is chip/sim. CC0.
//   emu CARD.img ESLITE.BIN [--seconds N] [--shots DIR] [--every N] [--cpi X] [--events FILE] [--race] [--log FILE] [--errors N (as devices.h)]
//   the clock chip, for cores from 26123001 on: --clock none|stopped|12h|SECONDS (devices.h)
//   writing to the card (chip/sim/devices.h): --keep 1 into the image file, --cutwrite N, --refuse N, --forget N, --garble N, --stuck N, --busy US
//   --timed 1.09: clocks like the chip's, with its caches (cpu.h; the factor fits three moments of chip/sim within 6 %), --tell: a line for every picture, --cut: check the savings of eslite/port/include/PortCut.h with every picture, --list MS: the large drawing commands of the first picture after that time, --state FILE: go on from a saved moment, --trace MS:LENGTH:FILE: code blocks for sim/cache/layout.cpp, --where MS:LENGTH:FILE: clocks per instruction for sim/where.py
// Events, one per line: "<ms> key NAME", "down NAME", "up NAME", "mouse DX DY BUTTONS [WHEEL]", "joy N BITS", "c64 ROWS (16 hex digits, 0 = pressed)", "shot NAME", "end"; "+<ms>" counts from the
// line before; "log TEXT" instead of a time waits until the log has shown this text.
#include "../../chip/sim/devices.h"
#include "../../eslite/port/include/hwmap.h"
#include "blit.h"
#include "state.h"
#include "cpu.h"
#include "mixer.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/stat.h>
using namespace std;
static Cpu cpu; static double cpi = 2.0; static uint64_t slip = 0; static long faults = 0; static FILE *logOut = stdout; static string shots = "."; static bool race = false;
static uint64_t cycles() { return (uint64_t)(cpu.timed ? cpu.T.clocks : cpu.count * cpi) + slip; }
static Mixer mixer;
static double ns() { return cycles() * 10.; }
static void fault(const char *s, uint32_t a = 0, uint32_t b = 0) { if(faults++ < 60) { printf("EMU %.3f s: %s %08x %08x (pc %08x, ra %08x)\n", ns() / 1e9, s, a, b, cpu.pc, cpu.x[1]); fflush(stdout); } }
// ---------------------------------------------------------------- the card, whole bytes at a time
struct Card : SdModel {
	bool sel = false; int have = 0xFF;
	void select(bool on) { if(on != sel) { have = 0xFF; cmd.clear(); } sel = on; }
	int byte(int v, double t) { if(!sel) { warm += 8; return 0xFF; } int r = have; if(take(v, t)) ; else if(!cmd.empty() || v >> 6 == 1) { cmd.push_back(v); if(cmd.size() == 6) { run(t); cmd.clear(); } }
		if(out.empty() && (multi || single) && t >= waitUntil) { block(t); if(single) single = false; } if(out.empty()) have = t < busyUntil ? 0 : 0xFF; else { have = out.front(); out.pop_front(); } return r; }
} card;
static uint32_t sh = ~0u, spiCtl = 0; static double spiEnd = 0; static struct { int blocks = 0, w = -1; uint32_t at = 0; bool on = false, badToken = false, badCrc = false; double next = 0; uint8_t buf[514]; } cp; static long copied = 0;
static RtcModel rtc;
static double byteNs() { return 8 * 2 * ((spiCtl & 255) + 1) * 10.; }
static int spiByte(int v, double t) { int r = card.byte(v, t); if(rtc.sel) { if(byteNs() < 1600) rtc.fault("clock faster than 5 MHz"); r = rtc.next(); rtc.take(v); } return r; }
static void copyUnit(double t) {
	while(cp.on && cp.next <= t) { int v = card.byte(0xFF, cp.next); cp.next += byteNs();
		if(cp.w < 0) { if(v == 0xFE) cp.w = 0; else if(v != 0xFF) { cp.badToken = true; cp.on = false; sh = v; } }
		else { cp.buf[cp.w++] = v; if(cp.w == 514) { if(SdModel::crc16(cp.buf, 512) != (cp.buf[512] << 8 | cp.buf[513])) cp.badCrc = true; memcpy(cpu.mem + (cp.at & Cpu::MASK), cp.buf, 512); cp.at += 512; ++copied; cp.w = -1; if(cp.badCrc || --cp.blocks == 0) cp.on = false; } } }
}
// ---------------------------------------------------------------- PS/2: the models' lines and the receivers of io.sv
static Ps2Model kbd(false), mouse(true); static int host = 15, lines = 15; struct Rx { int n = 0, sh = 0; bool old = true, fresh = false; int v = 0; double t = 0; } rx[2]; static uint32_t ien = 0, iw = 0, tper = 0; static double nextTimer = 0;
static void irqLine() { iw = (iw & ~4u) | (rx[0].fresh || rx[1].fresh ? 4 : 0); cpu.irq = iw & ien; }
static int settle = 20;
static void ps2(double t) {
	int a = kbd.edge(t, host & 3), b = mouse.edge(t, host >> 2 & 3); lines = a | b << 2;
	for(int k = 0; k < 2; ++k) { Rx &r = rx[k]; bool c = lines >> 2 * k & 1, d = lines >> (2 * k + 1) & 1; if(t - r.t > 200000) r.n = 0; if(r.old && !c) { r.t = t; if(!r.n) { if(!d) r.n = 1; r.sh = 0; } else if(r.n == 10) { r.n = 0; r.v = (r.sh & 255) | (__builtin_parity(r.sh & 511) ? 0 : 512); if(r.fresh) fault("A PS/2 BYTE WAS LOST", k, r.v); r.fresh = true; irqLine(); } else { r.sh |= d << (r.n - 1); ++r.n; } } r.old = c; }
}
// ---------------------------------------------------------------- the blitter
using soft::W; using soft::H; using soft::pixels; using soft::word; using soft::blit; static uint32_t drawTo = 0, shown = 0, showNext = 0, pictures = 0; static bool blitting = false; static double blitEnd = 0, blitTotal = 0; static uint32_t blitList = 0; static vector<uint8_t> before; static long lists = 0;
static void blitDone() { mixer.to(ns()); // everything that the list used must still be there: drawn again it must give the same picture
	blitting = cpu.T.busy = false; if(!race) return; vector<uint8_t> now(before); blit(blitList, (uint16_t *)now.data(), false); if(memcmp(now.data(), cpu.mem + drawTo, W * H * 2)) fault("SOMETHING CHANGED WHILE THE BLITTER USED IT", blitList, pictures);
}
static void shot(const string &name) { // 16-bit BMP of the screen that is shown
	uint8_t h[54] = {'B', 'M'}; auto put = [&](int a, uint32_t v) { memcpy(h + a, &v, 4); }; put(2, 54 + W * H * 2); put(10, 54); put(14, 40); put(18, W); put(22, H); h[26] = 1; h[28] = 16; put(34, W * H * 2);
	FILE *f = fopen((shots + "/" + name + ".bmp").c_str(), "wb"); if(!f) return; fwrite(h, 1, 54, f); for(int y = H - 1; y >= 0; --y) fwrite(cpu.mem + (shown & Cpu::MASK) + y * W * 2, 2, W, f); fclose(f);
}
// ---------------------------------------------------------------- how much work each picture is, and saved states for the exact chip simulation
// --cut: draw the list again without what a large panel hides (PortCut::Hidden) and compare the two pictures.
static bool cut = false; static long cutLists = 0, cutWords = 0; static double cutBefore = 0, cutAfter = 0;
static void cutTest(uint32_t v, uint32_t to, const vector<uint8_t> &old, double cost) {
	uint32_t *list = (uint32_t *)(cpu.mem + (v & 0x1FFFFFF)); size_t n = 0; while(list[n]) n += list[n] >> 16; vector<uint32_t> keep(list, list + n + 1); const size_t m = PortCut::Hidden(list, n);
	if(m != n || memcmp(keep.data(), list, n * 4)) { list[m] = 0; vector<uint8_t> second(old); const double c = blit(v, (uint16_t *)second.data(), false); ++cutLists; cutWords += n - m; cutBefore += cost; cutAfter += c; if(memcmp(second.data(), cpu.mem + to, W * H * 2)) fault("A PICTURE WITHOUT THE HIDDEN PARTS IS DIFFERENT", v, pictures); }
	copy(keep.begin(), keep.end(), list); }
static double listFrom = 1e18; static bool tell = false; static uint64_t used() { return cpu.timed ? cpu.T.clocks : cpu.count; } // --timed: clocks, else instructions
struct Pic { double ms = 0; uint64_t from = 0, work = 0, sum = 0; double blit = 0; int steps = 0; };
static struct { Pic now; vector<Pic> all; double blit = 0; void start(double t) { now.blit = blit; if(now.work) all.push_back(now); now = Pic(); now.ms = t / 1e6; now.from = used(); } } prof;
static void mark(int id) { if(id == 10) ++prof.now.steps; if(id == 13) { prof.now.work = used() - prof.now.from; if(tell) printf("PICTURE at %.3f s: CPU %.2f ms, %d steps, blitter %.2f ms\n", ns() / 1e9, prof.now.work / 1e5, prof.now.steps, prof.blit / 1e6); } }
static deque<pair<double, string>> saves; static uint32_t showNow();
// ---------------------------------------------------------------- registers
static uint32_t joy = 0x0FFFFFFF, keys[2] = {~0u, ~0u}, ctl = 0; static map<uint32_t, long> odd;
// The program waits for the blitter or the screen: time passes without computing every turn of its loop (not while a keyboard or mouse byte is on its way).
static bool skip = true; static void waiting() { static uint64_t last = 0; static int turns = 0; turns = cpu.count - last < 150 ? turns + 1 : 0; last = cpu.count; if(skip && turns > 8 && kbd.q.empty() && !kbd.state && mouse.q.empty() && !mouse.state && host == 15) slip += 300; }
static uint32_t ioRead(uint32_t a) {
	switch(a & 0xFFFFF) {
	case 0x00: return 0x45534C31; case 0x04: if(blitting) waiting(); return blitting; case 0x0C: if(shown != showNext) waiting(); return shown != showNext; case 0x10: waiting(); return pictures; case 0x14: return cycles() / 100; case 0x18: return cycles(); case 0x1C: { uint32_t v = iw; iw &= 4; irqLine(); return v; }
	case 0x20: return ctl | 9 << 16; case 0x24: return (joy & 0x7F) | (joy >> 7 & 0x7F) << 8 | (joy >> 14 & 0x7F) << 16 | (joy >> 21 & 0x7F) << 24; case 0x28: return keys[0]; case 0x2C: return keys[1]; case 0x30: return 0xFF; case 0x80: return mixer.read(ns());
	case 0x34: case 0x38: { Rx &r = rx[(a >> 2 & 1) ^ 1]; uint32_t v = r.v | (r.fresh ? 256 : 0); r.fresh = false; irqLine(); return v; } case 0x3C: return lines;
	case 0x40: return sh; case 0x44: return sh & 255; case 0x48: return ns() < spiEnd || cp.on; case 0x50: return 0; case 0x54: return cp.blocks | cp.on << 7 | cp.badToken << 8 | cp.badCrc << 9; case 0x58: return soft::core; }
	if(!odd[a]++) fault("READ OF AN UNKNOWN REGISTER", a); return 0;
}
static void ioWrite(uint32_t a, uint32_t v) {
	const double t = ns();
	switch(a & 0xFFFFF) {
	case 0x04: { if(blitting) fault("BLITTER STARTED WHILE BUSY", v); if(drawTo == shown || drawTo == showNext) fault("DRAWING INTO THE PICTURE ON THE SCREEN", drawTo); blitList = v; blitting = cpu.T.busy = true; ++lists; prof.start(t);  if(race || cut) before.assign(cpu.mem + drawTo, cpu.mem + drawTo + W * H * 2); soft::listing = t / 1e6 >= listFrom; if(soft::listing) listFrom = 1e18; double c = blit(v, (uint16_t *)(cpu.mem + drawTo), true); if(cut) cutTest(v, drawTo, before, c); c *= (cpu.timed ? 1.2 : 1); soft::listing = false; prof.blit = c; blitTotal += c; blitEnd = t + c; break; }
	case 0x08: if(blitting) fault("DRAW BUFFER CHANGED WHILE BUSY", v); drawTo = v & Cpu::MASK; break; case 0x0C: showNext = v & Cpu::MASK; break; case 0x1C: ien = v; irqLine(); break; case 0x20: ctl = v; if(v & 256) { printf("EMU: the program starts flash slot %u\n", v >> 12 & 15); exit(4); } break;
	case 0x3C: host = v & 15; break; case 0x48: spiCtl = v; card.select(v & 256); rtc.select(soft::core >= 0x26123001 && (v & 0x500) == 0x400, t); cp.on = false; break;
	case 0x40: { if(cp.on || t < spiEnd) fault("CARD USED WHILE BUSY", v); uint32_t r = 0; for(int i = 0; i < 4; ++i) r = r << 8 | spiByte(v >> (24 - 8 * i) & 255, t + i * byteNs()); sh = r; spiEnd = t + 4 * byteNs(); break; }
	case 0x44: if(cp.on || t < spiEnd) fault("CARD USED WHILE BUSY", v); sh = sh << 8 | spiByte(v & 255, t); spiEnd = t + byteNs(); break;
	case 0x54: if(cp.on) fault("COPY STARTED WHILE COPYING", v); cp.blocks = v >> 25; cp.at = v & 0x1FFFFFC; cp.w = -1; cp.on = cp.blocks; cp.badToken = cp.badCrc = false; cp.next = t; break;
	case 0x4C: tper = v; nextTimer = ns() + v * 1e3; break; case 0x50: break; case 0x80: case 0x84: mixer.write(a & 0xFF, v, ns()); break; default: if(!odd[a]++) fault("WRITE TO AN UNKNOWN REGISTER", a, v); }
}
static uint32_t showNow() { return showNext; }
static bool saveState(const string &file) { // only when the devices rest and the program is not inside its trap routine
	if(blitting || cp.on || card.multi || card.single || card.wst || ns() < card.busyUntil || (card.sel && !card.out.empty()) || ns() < spiEnd || !(cpu.mstatus & 8) || kbd.state || mouse.state || rx[0].fresh || rx[1].fresh) return false;
	State s{}; memcpy(s.magic, "ESSTATE1", 8); memcpy(s.x, cpu.x, 128); memcpy(s.f, cpu.f, 128); s.x[0] = 0; s.pc = cpu.pc; s.mstatus = cpu.mstatus; s.mie = cpu.mie; s.mtvec = cpu.mtvec; s.mscratch = cpu.mscratch; s.fcsr = cpu.fcsr; s.draw = drawTo; s.show = showNow(); s.ien = ien; s.ctl = ctl; s.spi = spiCtl; s.crcOn = card.crcOn; s.list = blitList; s.pictures = pictures; s.ns = ns();
	FILE *f = fopen(file.c_str(), "wb"); if(!f) return true; fwrite(&s, sizeof(s), 1, f); fwrite(cpu.mem, 1, Cpu::MASK + 1, f); fclose(f); printf("EMU: state at %.3f s in %s\n", ns() / 1e9, file.c_str()); return true;
}
// ---------------------------------------------------------------- events
static deque<pair<uint32_t, string>> toTake; static const map<string, int> SET2 = {{"escape", 0x76}, {"return", 0x5A}, {"space", 0x29}, {"backspace", 0x66}, {"tab", 0x0D}, {"left", 0x16B}, {"right", 0x174}, {"up", 0x175}, {"down", 0x172}, {"pageup", 0x17D}, {"pagedown", 0x17A}, {"home", 0x16C}, {"end", 0x169}, {"delete", 0x171}, {"shift", 0x12}, {"ctrl", 0x14}, {"f1", 5}, {"f2", 6}, {"f3", 4}, {"f4", 12}, {"f5", 3},
	{"a", 0x1C}, {"b", 0x32}, {"c", 0x21}, {"d", 0x23}, {"e", 0x24}, {"f", 0x2B}, {"g", 0x34}, {"h", 0x33}, {"i", 0x43}, {"j", 0x3B}, {"k", 0x42}, {"l", 0x4B}, {"m", 0x3A}, {"n", 0x31}, {"o", 0x44}, {"p", 0x4D}, {"q", 0x15}, {"r", 0x2D}, {"s", 0x1B}, {"t", 0x2C}, {"u", 0x3C}, {"v", 0x2A}, {"w", 0x1D}, {"x", 0x22}, {"y", 0x35}, {"z", 0x1A},
	{"1", 0x16}, {"2", 0x1E}, {"3", 0x26}, {"4", 0x25}, {"5", 0x2E}, {"6", 0x36}, {"7", 0x3D}, {"8", 0x3E}, {"9", 0x46}, {"0", 0x45}, {"-", 0x4E}, {"=", 0x55}, {".", 0x49}, {",", 0x41}};
struct Event { string log; double ms = 0; bool plus = false; vector<string> w; }; static deque<Event> events; static uint32_t heapTop = 0; static double lastEvent = 0; static string logTail;
static void press(const string &n, bool down) { auto i = SET2.find(n); if(i == SET2.end()) { printf("EMU: no key called %s\n", n.c_str()); exit(2); } if(i->second & 256) kbd.key(0xE0); if(!down) kbd.key(0xF0); kbd.key(i->second & 255); }
static bool doEvent(const vector<string> &w) {
	auto num = [&](size_t i) { return i < w.size() ? stol(w[i], nullptr, 0) : 0; };
	if(w[0] == "key") { press(w[1], true); events.push_front({"", 60, true, {"up", w[1]}}); } else if(w[0] == "down") press(w[1], true); else if(w[0] == "up") press(w[1], false); else if(w[0] == "mouse") mouse.move(num(1), num(2), num(3), num(4)); else if(w[0] == "joy") { int k = 7 * (num(1) - 1); joy = (joy | 127u << k) & ~((uint32_t)num(2) << k); }
	else if(w[0] == "c64") { uint64_t v = stoull(w[1], nullptr, 16); keys[0] = v; keys[1] = v >> 32; } else if(w[0] == "shot") { toTake.push_back({pictures + 7, w[1]}); pixels = true; } else if(w[0] == "end") return false; else { printf("EMU: what is %s?\n", w[0].c_str()); exit(2); } return true;
}
static void logLines() { static uint32_t at = 0; if(word(HW_LOG) != HW_LOGMAGIC) return; uint32_t end = word(HW_LOG + 4); if(end < at) at = 0; if(end - at > HW_LOGSIZE - 16) at = end - (HW_LOGSIZE - 16); for(; at != end; ++at) { char c = cpu.mem[HW_LOG + 16 + at % (HW_LOGSIZE - 16)]; fputc(c, logOut); logTail += c; static string l; if(c != '\n') l += c; else { size_t h = l.find("heap up to "); if(h != string::npos) heapTop = max<uint32_t>(heapTop, stoul(l.substr(h + 11), nullptr, 16)); if(!l.compare(0, 5, "SHOT ")) { toTake.push_back({pictures + 7, l.substr(5)}); pixels = true; } l.clear(); } } fflush(logOut); if(logTail.size() > 4000 && events.empty()) logTail.erase(0, 3000); }
int main(int n, char **v) {
	double seconds = 60, askAt = 0; string askFile; int asked = 0; long every = 0; string evFile, bin, profFile, stateFile, traceFile; double traceFrom = 0, traceTo = 0, whereFrom = 0, whereTo = 0; string whereFile; vector<string> pos;
	for(int i = 1; i < n; ++i) { string a = v[i]; auto next = [&] { return string(v[++i]); }; if(a == "--seconds") seconds = stod(next()); else if(a == "--core") soft::core = stoul(next(), nullptr, 16); else if(a == "--shots") { shots = next(); mkdir(shots.c_str(), 0755); } else if(a == "--every") every = stol(next()); else if(a == "--ask") { askAt = stod(next()) * 1e9; askFile = next(); } else if(a == "--cpi") cpi = stod(next()); else if(a == "--events") evFile = next(); else if(a == "--race") race = true; else if(a == "--noskip") skip = false; else if(a == "--timed") cpu.timing(stod(next())); else if(a == "--tell") tell = true; else if(a == "--list") listFrom = stod(next()); else if(a == "--cut") cut = soft::cutCheck = true; else if(a == "--where") { string f = next(); size_t c = f.find(':'), d = f.find(':', c + 1); whereFrom = stod(f.substr(0, c)) * 1e6; whereTo = whereFrom + stod(f.substr(c + 1, d - c - 1)) * 1e6; whereFile = f.substr(d + 1); cpu.where.resize(1 << 24); } else if(a == "--state") stateFile = next(); else if(a == "--trace") { string f = next(); size_t c = f.find(':'), d = f.find(':', c + 1); traceFrom = stod(f.substr(0, c)) * 1e6; traceTo = traceFrom + stod(f.substr(c + 1, d - c - 1)) * 1e6; traceFile = f.substr(d + 1); } else if(a == "--wav") mixer.open(next().c_str()); else if(a == "--profile") profFile = next(); else if(a == "--save") { string f = next(); size_t c = f.find(':'); saves.push_back({stod(f.substr(0, c)) * 1e6, f.substr(c + 1)}); } else if(a == "--log") logOut = fopen(next().c_str(), "w"); else if(a == "--mouse") mouse.on = mouse.wheel = true; else if(a == "--errors") card.crcEvery = stoi(next()); else if(a.size() > 2 && i + 1 < n && (card.option(a.substr(2), v[i + 1]) || rtc.option(a.substr(2), v[i + 1]))) ++i; else pos.push_back(a); }
	if(pos.size() != 2 || !card.open(pos[0])) { printf("emu CARD.img ESLITE.BIN [options]: see the first lines of emu.cpp\n"); return 2; } ifstream bf(pos[1], ios::binary); bin.assign(istreambuf_iterator<char>(bf), {}); uint32_t h[6]; if(bin.size() < 1024) return 2; memcpy(h, bin.data(), 24); if(h[0] != 0x31425345) { printf("not an ESLITE.BIN\n"); return 2; }
	if(!evFile.empty()) { ifstream f(evFile); for(string l; getline(f, l); ) { if(l.empty() || l[0] == '#') continue; Event e; istringstream s(l); string t; s >> t; if(t == "log") { getline(s, e.log); e.log.erase(0, 1); } else { e.plus = t[0] == '+'; e.ms = stod(t.substr(e.plus)); while(s >> t) e.w.push_back(t); } events.push_back(e); } }
	mixer.mem = cpu.mem; mixer.fault = [](const char *t, uint32_t a, uint32_t b) { fault(t, a, b); }; soft::mem = cpu.mem; soft::fault = [](const char *t, uint32_t a, uint32_t b) { fault(t, a, b); }; memset(cpu.mem, 0xA5, Cpu::MASK + 1); memcpy(cpu.mem + h[1], bin.data() + 512, h[2]); cpu.pc = h[3]; cpu.x[10] = h[4]; cpu.x[2] = 0x1FFFFF0; cpu.ioRead = ioRead; cpu.ioWrite = ioWrite; cpu.mark = mark; sort(saves.begin(), saves.end()); cpu.note = [](const char *s, uint32_t a, uint32_t b) { fault(s, a, b); };
	if(!stateFile.empty()) { // a saved moment (--save) goes on
		State s; ifstream f(stateFile, ios::binary); if(!f.read((char *)&s, sizeof(s)) || memcmp(s.magic, "ESSTATE1", 8) || !f.read((char *)cpu.mem, Cpu::MASK + 1)) { printf("EMU: no state in %s\n", stateFile.c_str()); return 2; }
		memcpy(cpu.x, s.x, 128); memcpy(cpu.f, s.f, 128); cpu.pc = s.pc; cpu.mstatus = s.mstatus; cpu.mie = s.mie; cpu.mtvec = s.mtvec; cpu.mscratch = s.mscratch; cpu.fcsr = s.fcsr; drawTo = s.draw; shown = showNext = s.show; ien = s.ien; ctl = s.ctl; spiCtl = s.spi; card.idle = false; card.up = true; card.warm = 100; card.crcOn = s.crcOn; card.select(spiCtl & 256); blitList = s.list; pictures = s.pictures; slip = s.ns / 10; seconds += s.ns / 1e9; }
	const bool always = race || cut || every; pixels = always; auto t0 = chrono::steady_clock::now(); double nextPic = ns(); const double PIC = 1e9 / 60.317; bool go = true; long nextShot = every; double due = 0;
	while(go && ns() < seconds * 1e9) {
		cpu.run(200); const double t = ns(); if(__builtin_expect(!whereFile.empty(), 0)) cpu.whereOn = t >= whereFrom && t < whereTo; if(__builtin_expect(!traceFile.empty(), 0)) { if(!cpu.trace2 && t >= traceFrom) { cpu.trace2 = fopen(traceFile.c_str(), "wb"); cpu.block = cpu.pc; } if(t >= traceTo) { fclose(cpu.trace2); cpu.trace2 = nullptr; traceFile.clear(); } } if(__builtin_expect(!saves.empty(), 0) && t >= saves.front().first && saveState(saves.front().second)) saves.pop_front(); copyUnit(t); if(host != 15 || lines != 15 || !kbd.q.empty() || kbd.state || !mouse.q.empty() || mouse.state || rx[0].n || rx[1].n || settle) { bool quiet = host == 15 && lines == 15 && kbd.q.empty() && !kbd.state && mouse.q.empty() && !mouse.state; settle = quiet ? max(0, settle - 1) : 2000; if(!settle) rx[0].n = rx[1].n = 0; ps2(t); } if(blitting && t >= blitEnd) blitDone();
		if(askAt && t >= askAt && t >= nextPic) { // as es.py shot: ask the game for a picture, take it, give the place back (hwmap.h)
			auto put = [](uint32_t a, uint32_t d) { memcpy(cpu.mem + a, &d, 4); };
			if(asked == 0) { printf("EMU: asked for a picture, answer word %08x\n", word(HW_PICTURE)); put(HW_ASK, 0x1234); asked = 1; }
			else if(asked == 1 && !word(HW_ASK)) { const uint32_t at = word(HW_PICTURE); printf("EMU: the picture is at %08x after %.0f ms\n", at, (t - askAt) / 1e6); if(at >= 0x10000 && at + 960000 <= HW_LOG) { const uint32_t was = shown; shown = at; shot(askFile); shown = was; } else fault("NO PICTURE", at, 0); put(HW_ASK, HW_GIVEBACK); asked = 2; }
			else if(asked == 2 && !word(HW_ASK)) { printf("EMU: given back, answer word %08x\n", word(HW_PICTURE)); askAt = 0; } }
		if(tper && t >= nextTimer) { nextTimer = max(nextTimer + tper * 1e3, t); iw |= 8; irqLine(); }
		if(t >= nextPic) { nextPic += PIC; ++pictures; shown = showNext; iw |= 1; irqLine(); logLines(); while(!toTake.empty() && pictures >= toTake.front().first) { shot(toTake.front().second); toTake.pop_front(); pixels = always || !toTake.empty(); } if(every && pictures >= (uint32_t)nextShot) { nextShot += every; char b[40]; snprintf(b, sizeof(b), "p%06u", pictures); shot(b); }
			while(go && !events.empty()) { Event &e = events.front(); if(!e.log.empty()) { size_t p = logTail.find(e.log); if(p == string::npos) break; logTail.erase(0, p + e.log.size()); lastEvent = t; events.pop_front(); continue; } due = (e.plus ? lastEvent : 0) + e.ms * 1e6; if(t < due) break; vector<string> w = e.w; events.pop_front(); lastEvent = t; go = doEvent(w); } }
	}
	if(!whereFile.empty()) { FILE *f = fopen(whereFile.c_str(), "w"); for(size_t i = 0; i < cpu.where.size(); ++i) if(cpu.where[i].first) fprintf(f, "%zx %u %.0f\n", i * 2, cpu.where[i].first, cpu.where[i].second); fclose(f); if((f = fopen((whereFile + ".miss").c_str(), "wb"))) { fwrite(cpu.missed.data(), 8, cpu.missed.size(), f); fclose(f); } }
	if(!profFile.empty()) { // pictures: ms, thousand instructions, steps, blitter ms; then the hardest
		FILE *f = fopen(profFile.c_str(), "w"); vector<Pic> p = prof.all; for(auto &x : p) fprintf(f, "%.1f\t%.0f\t%d\t%.1f\n", x.ms, x.work / 1e3, x.steps, x.blit / 1e6); fclose(f);
		sort(p.begin(), p.end(), [](const Pic &a, const Pic &b) { return a.work > b.work; }); printf("EMU: %zu pictures; thousand %s each: ", p.size(), cpu.timed ? "clocks" : "instructions"); for(double q : {0., .001, .01, .05, .5}) printf("%s%.0f (%.1f s, %d steps)", q ? q == .5 ? ", middle " : ", " : "most ", p[p.size() * q].work / 1e3, p[p.size() * q].ms / 1e3, p[p.size() * q].steps); printf("\n"); }
	uint32_t deep = HW_STACK; while(deep < 0x2000000 && cpu.mem[deep] == 0xA5) ++deep; logLines(); double real = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
	printf("EMU: %.1f s of the core in %.1f s, %.0f million instructions (%.0f per us), %u pictures shown, %ld lists of %.0f words, blitter busy %.0f %%, %ld blocks from the card, %ld to it (%ld dates), %ld faults, %ld events left; the stack was %u KB deep, the heap grew to %08x\n", ns() / 1e9, real, cpu.count / 1e6, cpu.count / 1e6 / real, pictures, lists, lists ? (double)soft::words_ / lists : 0., 100 * blitTotal / ns(), copied, card.written, card.dated, faults + card.bad + rtc.bad, (long)events.size(), (0x2000000 - deep) >> 10, heapTop);
	if(cpu.timed) printf("EMU: %.2f clocks per instruction, refills: code %.0f and %.0f from the line ahead, data %.0f per 1000 instructions / 1000\n", cpu.T.clocks / cpu.count, 1e6 * cpu.T.im / cpu.count, 1e6 * cpu.T.ib / cpu.count, 1e6 * cpu.T.dm / cpu.count);
	if(cut) printf("EMU: %ld lists were shorter without the hidden parts (%ld words each), blitter %.1f instead of %.1f ms; %ld ring segments looked at\n", cutLists, cutWords / max(1l, cutLists), 1.2e-6 * cutAfter / max(1l, cutLists), 1.2e-6 * cutBefore / max(1l, cutLists), soft::cutRings);
	mixer.close(ns()); printf("EMU: %u sounds started, at most %u together, loudest %d %%, %llu samples cut off\n", mixer.starts, mixer.most, mixer.peak * 100 / 32768, (unsigned long long)mixer.cut);
	return faults + card.bad + rtc.bad ? 1 : 0;
}
