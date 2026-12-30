// ES-lite Stage 2b: cycle-accurate run of the generated CPU (Verilator) with a model of the
// planned memory system: SDRAM with interleaved banks on its own clock, a merging store
// buffer, and scan-out and blitter traffic in simulated real time.
//
// Usage: tb <program.elf | snapshot.snap> [key=value ...]
//   out=FILE        the program's stdout            marks=FILE   one line per MARK
//   steps=N         stop at the Nth STEP_BEGIN mark after the start (0: run to the end)
//   cpu=MHz sdram=MHz                               clocks (default 100, 133.333)
//   depth=N merge=B age=N                           store buffer: entries, bytes per entry, wait
//   scan=0|1        800x600x16 scan-out             blit=NAME    blitter load: none f10 sol f30 map
//   ipre=N          N > 0: buffer for N code lines after the last one asked for; a line in an
//                   even place brings the next one in the same burst
//   dpre=N          N > 0: a load miss brings the other half of its 64 bytes too; N such lines kept
//   hit=N           clocks from the question to the first word out of these buffers (default 2)
//   ideal=N         N > 0: no SDRAM; every line refill takes N CPU clocks, stores are free
//   prof=FILE       per-pc retired instructions and cycles; part=step|draw: only that part
//   tree=FILE       clocks per function with everything it calls, and per caller (tree.py)
//   trace=FILE      every SDRAM access, for tests/sdramcheck.py (big: use with cycles=N)
#include "Vcpu.h"
#include "verilated.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <map>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include "stub.h"

using std::string;
#define CPU_SIGNAL(n) cpu->CPU_MODULE->n

static uint8_t *mem;
static std::map<string, string> opt;
static double num(const char *k, double d) { auto it = opt.find(k); return it == opt.end() ? d : atof(it->second.c_str()); }
template<class T> static T &M(uint32_t a) { return *reinterpret_cast<T *>(mem + a); }

// ---- SDRAM -------------------------------------------------------------------------------
enum Port { SCAN, IREAD, DREAD, STORE, BLIT, IPRE, PORTS };
struct Request { int port = 0; uint32_t addr = 0; int words = 0; bool wr = false; uint64_t arrive = 0; uint64_t tag = 0; };
struct Sdram {
	double mhz; int tRCD, tRP, tWR, tRC, CL = 2;
	uint64_t t = 0, dataFree = 0, bankReady[4] = {}, column[4] = {}, nextRefresh = 0, busy = 0, served[PORTS] = {}, words[PORTS] = {};
	bool lastWrite = false, refresh = false; unsigned columns = 0;
	std::deque<Request> q[PORTS];
	FILE *trace = nullptr;
	bool scanUrgent = false, storeUrgent = false, preUrgent = false;
	void init(double f)
	{
		mhz = f;
		auto c = [f](double ns) { return static_cast<int>(ceil(ns * f / 1000. - 1e-6)); };
		tRCD = c(20); tRP = c(20); tWR = c(15); tRC = c(63);
		nextRefresh = c(7800);
	}
	static int bank(uint32_t a) { return (a >> 6) & 3; }
	// Start a request if its bank is free; returns the tick of its first data word.
	template<class F> void step(F &&started)
	{
		if(t >= nextRefresh)
		{
			refresh = true;
			nextRefresh += static_cast<uint64_t>(ceil(7800 * mhz / 1000.));
		}
		if(refresh)
		{
			uint64_t s = std::max(t, dataFree);
			for(uint64_t b : bankReady) s = std::max(s, b);
			if(s == t)
			{
				for(uint64_t &b : bankReady) b = t + tRC;
				dataFree = std::max(dataFree, t + tRC);
				busy += tRC;
				refresh = false;
				if(trace) fprintf(trace, "R %lu\n", t);
			}
			++t;
			return;
		}
		if(dataFree <= t + tRCD + CL && std::find(column, column + 4, t) == column + 4)
		{
			// Priority: scan-out when its FIFO runs low, CPU reads, a full store buffer,
			// scan-out, blitter, other stores.
			int order[9], n = 0;
			if(scanUrgent) order[n++] = SCAN;
			if(storeUrgent) order[n++] = STORE;
			order[n++] = DREAD; order[n++] = IREAD;
			if(preUrgent) order[n++] = IPRE;
			order[n++] = SCAN; order[n++] = IPRE; order[n++] = STORE; order[n++] = BLIT;
			for(int i = 0; i < n; ++i)
			{
				auto &p = q[order[i]];
				if(p.empty() || p.front().arrive > t || bankReady[bank(p.front().addr)] > t)
					continue;
				Request r = p.front();
				p.pop_front();
				uint64_t first = r.wr ? std::max(t + tRCD, dataFree + (lastWrite ? 0 : 2))
					: std::max(t + tRCD + CL, dataFree + (lastWrite ? 1 + CL : 0));
				uint64_t end = first + r.words;
				busy += end - std::max(dataFree, t);
				dataFree = end;
				bankReady[bank(r.addr)] = std::max(t + tRC, end + (r.wr ? tWR : 0) + tRP);
				lastWrite = r.wr;
				column[columns++ & 3] = r.wr ? first : first - CL; // command slots of the last READ/WRITE commands
				++served[r.port];
				words[r.port] += r.words;
				if(trace) fprintf(trace, "A %lu %d %d %d %lu %d %lu\n", t, r.port, bank(r.addr), r.wr, first, r.words, r.arrive);
				started(r, first);
				break;
			}
		}
		++t;
	}
};

// ---- Scan-out: 800x600 at 60 Hz, 16 bits, FIFO of 512 words, 32-word bursts --------------
struct Scan {
	bool on = false; double level = 512; int asked = 0; uint32_t addr = 0x1E00000; uint64_t underruns = 0;
	void step(Sdram &s, double ns, double dns)
	{
		if(!on) return;
		double line = 26400., inFrame = fmod(ns, 628 * line);
		bool active = inFrame < 600 * line && fmod(inFrame, line) < 20000.;
		if(active)
		{
			level -= dns / 25.;
			if(level < 0) { ++underruns; level = 0; }
		}
		if(level + asked + 32 <= 512 && s.q[SCAN].empty())
		{
			s.q[SCAN].push_back({SCAN, addr, 32, false, s.t + 1, 0});
			asked += 32;
			addr = 0x1E00000 + (addr + 64 - 0x1E00000) % 960000;
		}
		s.scanUrgent = level < 192;
	}
};

// ---- Blitter: one frame's measured load, started every 1/30 s (stage1b-results, 4.3) -----
struct Blit {
	bool on = false; double box, wr, rd, lines, cmd; // per frame: box pixels, pixels written, read back, texture lines, command words
	uint64_t frame = 0, spansLeft = 0, spans = 0; double startNs = 0, readyNs = 0, clkNs = 10, dl = 0, dr = 0, dc = 0;
	int reads = 0, writes = 0; uint32_t rng = 12345; double sumMs = 0, maxMs = 0; uint64_t done = 0;
	void init(const string &n)
	{
		on = true;
		if(n == "f10") { box = 1.29e6; wr = 666e3; rd = 61e3; lines = 14.7e3; cmd = 5062; }
		else if(n == "sol") { box = 1.27e6; wr = 635e3; rd = 50e3; lines = 21.5e3; cmd = 4620; }
		else if(n == "f30") { box = 1.56e6; wr = 740e3; rd = 95e3; lines = 30.8e3; cmd = 8799; }
		else on = false;
		spans = static_cast<uint64_t>(wr / 32);
	}
	uint32_t next() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
	void step(Sdram &s, double ns)
	{
		if(!on) return;
		if(!spansLeft && !reads && !writes && ns >= frame * 1e9 / 30.)
		{
			startNs = std::max(ns, frame * 1e9 / 30.); ++frame; spansLeft = spans; readyNs = ns;
		}
		// The next span may start when the last one's pixels are computed, its reads are
		// back and at most one write burst is still waiting.
		if(spansLeft && ns >= readyNs && !reads && writes < 2)
		{
			auto push = [&](int words, bool w) {
				s.q[BLIT].push_back({BLIT, (next() & 0x1FFFFC0u), words, w, s.t + 1, 0});
				++(w ? writes : reads);
			};
			for(dl += lines / spans; dl >= 1.; dl -= 1.) push(16, false);
			for(dr += rd / 32 / spans; dr >= 1.; dr -= 1.) push(32, false);
			for(dc += cmd * 2 / 32 / spans; dc >= 1.; dc -= 1.) push(32, false);
			push(32, true);
			readyNs = ns + box / spans * clkNs;
			if(!--spansLeft) { double ms = (readyNs - startNs) / 1e6; sumMs += ms; maxMs = std::max(maxMs, ms); ++done; }
		}
	}
};

// ---- Program loading and system calls ----------------------------------------------------
static uint32_t brkNow, ioRegs[16]; static bool exited = false; static int exitCode = 0; static FILE *outFile;
static double simNs = 0;

static void loadStub(uint32_t gp, uint32_t sp, uint32_t a0, uint32_t a1, uint32_t entry)
{
	memcpy(mem, stub_bin, stub_bin_len);
	uint32_t p[5] = {gp, sp, a0, a1, entry};
	memcpy(mem + 4, p, sizeof(p));
}

static void load(const string &path)
{
	FILE *f = fopen(path.c_str(), "rb");
	if(!f) { perror(path.c_str()); exit(1); }
	uint32_t h[8];
	if(fread(h, 4, 1, f) != 1) exit(1);
	if(h[0] == 0x50414E53) // "SNAP": gp, context, longjmp, break, regions; then (address, size, bytes)
	{
		if(fread(h + 1, 4, 5, f) != 5) exit(1);
		for(uint32_t i = 0; i < h[5]; ++i)
		{
			uint32_t r[2];
			if(fread(r, 4, 2, f) != 2 || fread(mem + r[0], 1, r[1], f) != r[1]) { fprintf(stderr, "short snapshot\n"); exit(1); }
			printf("snapshot region %08x + %u\n", r[0], r[1]);
		}
		brkNow = h[4];
		loadStub(h[1], 0xF000, h[2], 1, h[3]);
	}
	else // ELF32
	{
		uint8_t e[52];
		rewind(f);
		if(fread(e, 1, 52, f) != 52) exit(1);
		uint32_t entry = *reinterpret_cast<uint32_t *>(e + 24), phoff = *reinterpret_cast<uint32_t *>(e + 28);
		int phnum = *reinterpret_cast<uint16_t *>(e + 44);
		for(int i = 0; i < phnum; ++i)
		{
			uint32_t p[8];
			fseek(f, phoff + 32 * i, SEEK_SET);
			if(fread(p, 4, 8, f) != 8) exit(1);
			if(p[0] != 1) continue;
			fseek(f, p[1], SEEK_SET);
			if(fread(mem + p[2], 1, p[4], f) != p[4]) exit(1);
			brkNow = std::max(brkNow, (p[2] + p[5] + 4095) & ~4095u);
		}
		uint32_t sp = 0x1D00000; // argc = 1, argv = {"prog", 0}, envp = {0}
		strcpy(reinterpret_cast<char *>(mem + sp + 64), "prog");
		M<uint32_t>(sp) = 1; M<uint32_t>(sp + 4) = sp + 64;
		loadStub(0, sp, 0, 0, entry);
	}
	fclose(f);
}

static void syscallNow(uint32_t n)
{
	const uint32_t *a = ioRegs; int32_t r = -38; bool wrote = false;
	auto ret = [](long v) { return static_cast<int32_t>(v < 0 ? -errno : v); };
	switch(n)
	{
	case 291: r = -2; break; // statx: newlib only asks it for the buffer size
	case 64: r = a[0] == 1 || a[0] == 2 ? static_cast<int32_t>(fwrite(mem + a[1], 1, a[2], a[0] == 1 ? outFile : stderr)) : ret(write(a[0], mem + a[1], a[2])); break;
	case 56: r = ret(openat(AT_FDCWD, reinterpret_cast<char *>(mem + a[1]), O_RDONLY)); break;
	case 57: r = a[0] > 2 ? ret(close(a[0])) : 0; break;
	case 63: r = ret(read(a[0], mem + a[1], a[2])); wrote = true; break;
	case 62: { off_t o = lseek(a[0], static_cast<int64_t>(static_cast<uint64_t>(a[1]) << 32 | a[2]), a[4]);
		r = ret(o < 0 ? -1 : 0); M<int64_t>(a[3]) = o; wrote = true; break; }
	case 214: if(a[0]) brkNow = a[0]; r = brkNow; break;
	case 403: { uint64_t ns = static_cast<uint64_t>(simNs); M<int64_t>(a[1]) = ns / 1000000000; M<int32_t>(a[1] + 8) = ns % 1000000000;
		M<int32_t>(a[1] + 12) = 0; r = 0; wrote = true; break; }
	case 93: case 94: exited = true; exitCode = a[0]; r = 0; break;
	default: fprintf(stderr, "system call %u not supported\n", n); break;
	}
	ioRegs[8] = r; ioRegs[9] = wrote;
}

int main(int argc, char **argv)
{
	for(int i = 2; i < argc; ++i)
	{
		string s = argv[i]; size_t e = s.find('=');
		opt[s.substr(0, e)] = e == string::npos ? "1" : s.substr(e + 1);
	}
	mem = static_cast<uint8_t *>(mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
	load(argv[1]);
	outFile = opt.count("out") ? fopen(opt["out"].c_str(), "w") : stdout;
	FILE *marks = opt.count("marks") ? fopen(opt["marks"].c_str(), "w") : nullptr;
	const double cpuNs = 1000. / num("cpu", 100), sdNs = 1000. / num("sdram", 133.3333333);
	const int depth = num("depth", 4), mergeBytes = num("merge", 16), age = num("age", 16), ideal = num("ideal", 0);
	const uint64_t maxSteps = num("steps", 0), maxCycles = num("cycles", 0);
	Sdram sd; sd.init(1000. / sdNs);
	if(opt.count("trace")) sd.trace = fopen(opt["trace"].c_str(), "w");
	Scan scan; scan.on = num("scan", 1) != 0 && !ideal;
	Blit blit; blit.clkNs = cpuNs * num("blitclk", 1); if(opt.count("blit") && !ideal) blit.init(opt["blit"]);

	struct StoreEntry { uint32_t block; uint32_t lo, hi; uint64_t cycle; bool issued; uint64_t id; };
	std::deque<StoreEntry> sb; uint64_t storeId = 0, storesMerged = 0, storeCmds = 0;
	// first = the word a CPU with early restart asks for first (0 otherwise). data = the line as it was when
	// the read was sent: a later store must not show up in it, because real SDRAM would not show it either.
	struct Read { uint32_t addr; int beats; bool io, sent; uint64_t cycle; uint32_t first = 0; uint32_t data[8] = {}; };
	// Order of the words when the line is read from word w on: this half of the line, wrapping inside it, then the
	// other half from its start (two bursts of 8 on a 16-bit SDRAM). w = 0 is the plain order.
	auto wordAt = [](uint32_t w, int b) { return b < 4 ? (w & 4) | ((w + b) & 3) : (~w & 4) | (b & 3); };
	std::deque<Read> dreads, ireads;            // accepted and not yet answered, in order
	struct Beat { double ns; uint32_t data; bool last; uint64_t asked; };
	std::deque<Beat> dbeats, ibeats;            // answers on their way
	uint64_t cycle = 0, insns = 0, loads = 0, stores = 0, nI = 0, nD = 0, steps = 0, latI = 0, latD = 0, storeStall = 0, calls = 0, handler = 0;
	uint64_t dwait = 0, iwait = 0;
	struct ProfEntry { uint64_t n = 0, cyc = 0; };
	std::unordered_map<uint32_t, ProfEntry> prof; bool profiling = opt.count("prof") && !opt.count("part"); const int profFrom = !opt.count("part") ? 0 : opt["part"] == "draw" ? 12 : 10; uint64_t lastRetire = 0;

	// Shadow call stack for tree=: entry address, clock at entry; self time goes to the parent's sum on return.
	struct Frame { uint32_t entry, back; uint64_t start; };
	std::vector<Frame> frames; const bool tree = opt.count("tree"); bool called = false; uint32_t back = 0;
	std::map<std::pair<uint32_t, uint32_t>, ProfEntry> edges; std::unordered_map<uint32_t, int> active; std::unordered_map<uint32_t, ProfEntry> whole;
	auto leave = [&]() {
		Frame f = frames.back(); frames.pop_back(); uint64_t c = cycle - f.start;
		auto &e = edges[{frames.empty() ? 0 : frames.back().entry, f.entry}]; ++e.n; e.cyc += c;
		auto &w = whole[f.entry]; ++w.n; if(!--active[f.entry]) w.cyc += c;
	};

	auto *cpu = new Vcpu;
	cpu->reset = 1; cpu->clk = 0; cpu->timerInterrupt = cpu->externalInterrupt = cpu->softwareInterrupt = 0;
	cpu->dBus_cmd_ready = 0; cpu->iBus_cmd_ready = 0; cpu->dBus_rsp_valid = 0; cpu->iBus_rsp_valid = 0;
	cpu->dBus_rsp_payload_error = 0; cpu->iBus_rsp_payload_error = 0; cpu->dBus_rsp_payload_last = 0;
	const int readLat = num("readlat", 2); // SDRAM ticks: input register and clock crossing, then one CPU clock (9 = as slow as gfx/rtl/sdram_ctl.sv with a FIFO each way)

	auto lineDone = [&](bool isI, const Read &r, uint64_t first) {
		for(int b = 0; b < r.beats; ++b)
			(isI ? ibeats : dbeats).push_back({(first + 2 * b + 2 + readLat) * sdNs + cpuNs * 0.999, isI ? M<uint32_t>(r.addr + 4 * b) : r.data[wordAt(r.first, b)], b == r.beats - 1, r.cycle});
	};
	// Read-ahead buffers. ns = when the line's first word is there (< 0: not started yet).
	struct Ahead { uint32_t line; double ns; };
	const int ipre = num("ipre", 0), dpre = num("dpre", 0); const double hitNs = (num("hit", 2) - 0.001) * cpuNs;
	std::deque<Ahead> ibuf, dbuf; bool iwaiting = false; uint64_t iasked = 0, ihits = 0, dhits = 0;
	auto fromBuffer = [&](std::deque<Beat> &to, uint32_t line, double ns, uint64_t asked, uint32_t word = 0) {
		for(int b = 0; b < 8; ++b)
			to.push_back({std::max(ns + 2 * b * sdNs, simNs + hitNs), M<uint32_t>(line * 32 + 4 * wordAt(word, b)), b == 7, asked});
	};
	auto lineNs = [&](uint64_t first) { return (first + 2 + readLat) * sdNs + cpuNs * 0.999; };
	auto fetchAhead = [&](uint32_t line) { // keep ipre lines after this one in the buffer or on their way
		uint32_t next = ibuf.empty() ? line + 1 : ibuf.back().line + 1;
		while(next <= line + ipre)
		{
			int lines = !(next & 1) && next + 1 <= line + ipre ? 2 : 1;
			sd.q[IPRE].push_back({IPRE, next * 32, 16 * lines, false, sd.t + 2, 0});
			for(int i = 0; i < lines; ++i) ibuf.push_back({next++, -1});
		}
	};
	auto finish = [&]() {
		double ms = simNs / 1e6;
		printf("END cycles %lu, %.3f ms, instructions %lu (CPI %.3f), system calls %lu\n", cycle, ms, insns, double(cycle - handler) / std::max<uint64_t>(1, insns), calls);
		printf("CACHE I refills %lu (mean %.1f clocks), D refills %lu (mean %.1f clocks)\n", nI, double(latI) / std::max<uint64_t>(1, nI), nD, double(latD) / std::max<uint64_t>(1, nD));
		printf("STORES %lu, SDRAM writes %lu (%.2f stores each), CPU stalled on a full buffer %lu clocks\n", storeCmds, sd.served[STORE], double(storeCmds) / std::max<uint64_t>(1, sd.served[STORE]), storeStall);
		printf("SDRAM busy %.1f %%; MB/s: scan %.1f, I %.1f, D %.1f, stores %.1f, blitter %.1f; scan-out underruns %lu\n", 100. * sd.busy / std::max<uint64_t>(1, sd.t),
			sd.words[SCAN] * 2e-3 / ms, sd.words[IREAD] * 2e-3 / ms, sd.words[DREAD] * 2e-3 / ms, sd.words[STORE] * 2e-3 / ms, sd.words[BLIT] * 2e-3 / ms, scan.underruns);
		if(ipre || dpre) printf("AHEAD I %lu of %lu refills from the buffer, D %lu of %lu; read ahead %.1f MB/s\n", ihits, nI, dhits, nD, sd.words[IPRE] * 2e-3 / ms);
		if(blit.done) printf("BLITTER frames %lu, mean %.2f ms, longest %.2f ms\n", blit.done, blit.sumMs / blit.done, blit.maxMs);
		if(tree)
		{
			while(!frames.empty()) leave();
			FILE *f = fopen(opt["tree"].c_str(), "w");
			for(auto &[a, e] : whole) fprintf(f, "F %08x %lu %lu\n", a, e.n, e.cyc);
			for(auto &[a, e] : edges) fprintf(f, "E %08x %08x %lu %lu\n", a.first, a.second, e.n, e.cyc);
			fclose(f);
		}
		if(opt.count("prof"))
		{
			FILE *f = fopen(opt["prof"].c_str(), "w");
			for(auto &[pc, e] : prof) fprintf(f, "%08x %lu %lu\n", pc, e.n, e.cyc);
			fclose(f);
		}
		fflush(nullptr);
	};

	for(;; ++cycle)
	{
		simNs = cycle * cpuNs;
		// Memory system up to this clock edge.
		while((sd.t + 1) * sdNs <= simNs)
		{
			double ns = sd.t * sdNs;
			scan.step(sd, ns, sdNs);
			blit.step(sd, ns);
			sd.storeUrgent = static_cast<int>(sb.size()) >= depth;
			sd.preUrgent = iwaiting;
			sd.step([&](const Request &r, uint64_t first) {
				if(r.port == SCAN) { scan.level += 32; scan.asked -= 32; }
				else if(r.port == BLIT) { --(r.wr ? blit.writes : blit.reads); if(!r.wr) blit.readyNs = std::max(blit.readyNs, (first + r.words) * sdNs); }
				else if(r.port == STORE) sb.pop_front();
				else if(r.port == IPRE)
				{
					for(Ahead &e : ibuf) if(e.ns < 0 && e.line - r.addr / 32 < static_cast<uint32_t>(r.words / 16)) e.ns = lineNs(first + 16 * (e.line - r.addr / 32));
					if(iwaiting && !ibuf.empty() && ibuf.front().ns >= 0)
					{ fromBuffer(ibeats, ibuf.front().line, ibuf.front().ns, iasked); ibuf.pop_front(); iwaiting = false; }
				}
				else
				{
					auto &reads = r.port == IREAD ? ireads : dreads;
					lineDone(r.port == IREAD, reads.front(), first); reads.pop_front();
					if(r.words == 32) // the second half goes to a buffer
						for(Ahead &e : r.port == IREAD ? ibuf : dbuf) if(e.line == ((r.addr / 32) ^ 1) && e.ns < 0) e.ns = lineNs(first + 16);
				}
			});
		}
		// Answers to the CPU.
		cpu->dBus_rsp_valid = !dbeats.empty() && dbeats.front().ns <= simNs;
		if(cpu->dBus_rsp_valid)
		{
			cpu->dBus_rsp_payload_data = dbeats.front().data; cpu->dBus_rsp_payload_last = dbeats.front().last;
			if(dbeats.front().last) latD += cycle - dbeats.front().asked;
			dbeats.pop_front();
		}
		cpu->iBus_rsp_valid = !ibeats.empty() && ibeats.front().ns <= simNs;
		if(cpu->iBus_rsp_valid)
		{
			cpu->iBus_rsp_payload_data = ibeats.front().data;
			if(ibeats.front().last) latI += cycle - ibeats.front().asked;
			ibeats.pop_front();
		}
		cpu->dBus_cmd_ready = ideal || (static_cast<int>(sb.size()) < depth && dreads.size() < 2);
		cpu->iBus_cmd_ready = ireads.empty() && !iwaiting;
		cpu->reset = cycle < 8;
		cpu->clk = 0;
		cpu->eval();

		// What the CPU does in this clock.
		if(cycle >= 8)
		{
			if(cpu->dBus_cmd_valid && !cpu->dBus_cmd_ready && cpu->dBus_cmd_payload_wr) ++storeStall;
			if(cpu->dBus_cmd_valid && cpu->dBus_cmd_ready)
			{
				uint32_t a = cpu->dBus_cmd_payload_address; bool io = (a >> 28) == 0xF;
				if(cpu->dBus_cmd_payload_wr)
				{
					uint32_t d = cpu->dBus_cmd_payload_data; int m = cpu->dBus_cmd_payload_mask; uint32_t w = a & ~3u;
					if(io)
					{
						ioRegs[(a >> 2) & 15] = d;
						if((a & 63) == 28) { ++calls; syscallNow(d); }
					}
					else
					{
						for(int b = 0; b < 4; ++b) if(m >> b & 1) mem[w + b] = d >> (8 * b);
						++storeCmds;
						uint32_t lo = w + __builtin_ctz(m), hi = w + 32 - __builtin_clz(m);
						uint32_t block = w / mergeBytes;
						if(!ideal)
						{
							if(!sb.empty() && !sb.back().issued && sb.back().block == block)
							{ sb.back().lo = std::min(sb.back().lo, lo); sb.back().hi = std::max(sb.back().hi, hi); ++storesMerged; }
							else sb.push_back({block, lo, hi, cycle, false, ++storeId});
						}
					}
				}
				else
				{
					int beats = cpu->dBus_cmd_payload_size == 5 ? 8 : 1; uint32_t w = beats == 8 ? a & ~31u : a & ~3u, word = beats == 8 ? (a >> 2) & 7 : 0;
					if(io) dbeats.push_back({simNs + 2 * cpuNs, ioRegs[(a >> 2) & 15], true, cycle});
					else
					{
						++nD;
						if(ideal) for(int b = 0; b < beats; ++b) dbeats.push_back({simNs + (ideal - beats + 1 + b) * cpuNs, M<uint32_t>(w + 4 * (beats == 8 ? wordAt(word, b) : 0u)), b == beats - 1, cycle});
						else
						{
							auto e = std::find_if(dbuf.begin(), dbuf.end(), [&](const Ahead &x) { return beats == 8 && x.line == w / 32 && x.ns >= 0; });
							if(e != dbuf.end()) { ++dhits; fromBuffer(dbeats, w / 32, e->ns, cycle, word); dbuf.erase(e); }
							else dreads.push_back({w, beats, false, false, cycle, word});
						}
					}
				}
			}
			if(cpu->iBus_cmd_valid && cpu->iBus_cmd_ready)
			{
				uint32_t a = cpu->iBus_cmd_payload_address & ~31u;
				++nI;
				if(ideal) for(int b = 0; b < 8; ++b) ibeats.push_back({simNs + (ideal - 8 + 1 + b) * cpuNs, M<uint32_t>(a + 4 * b), b == 7, cycle});
				else if(ipre)
				{
					uint32_t line = a / 32; size_t i = 0;
					while(i < ibuf.size() && ibuf[i].line != line) ++i;
					if(i < ibuf.size())
					{
						++ihits; ibuf.erase(ibuf.begin(), ibuf.begin() + i); iasked = cycle;
						if(ibuf.front().ns >= 0) { fromBuffer(ibeats, line, ibuf.front().ns, cycle); ibuf.pop_front(); }
						else iwaiting = true;
					}
					else
					{
						ibuf.clear(); sd.q[IPRE].clear();
						ireads.push_back({a, 8, false, true, cycle});
						sd.q[IREAD].push_back({IREAD, a, line & 1 ? 16 : 32, false, sd.t + 2, 0});
						if(!(line & 1)) ibuf.push_back({line + 1, -1});
					}
					fetchAhead(line);
				}
				else ireads.push_back({a, 8, false, true, cycle}), sd.q[IREAD].push_back({IREAD, a, 16, false, sd.t + 2, 0});
			}
			// A load waits for older stores to its line; everything else may pass them.
			bool force = false;
			if(!dreads.empty() && !dreads.front().sent)
			{
				Read &r = dreads.front();
				for(const StoreEntry &e : sb) if(e.lo / 32 == r.addr / 32 || (e.hi - 1) / 32 == r.addr / 32) force = true;
				if(!force)
				{
					// The other half is only kept if no store to it is still waiting.
					uint32_t other = (r.addr / 32) ^ 1; bool both = dpre && r.beats == 8;
					for(const StoreEntry &e : sb) if(e.lo / 32 == other || (e.hi - 1) / 32 == other) both = false;
					for(const Ahead &e : dbuf) if(e.line == other) both = false;
					if(both) { dbuf.push_back({other, -1}); if(static_cast<int>(dbuf.size()) > dpre) dbuf.pop_front(); }
					for(int b = 0; b < r.beats; ++b) r.data[b] = M<uint32_t>(r.addr + 4 * b);
					r.sent = true; sd.q[DREAD].push_back({DREAD, r.addr, both ? 32 : r.beats * 2, false, sd.t + 2, 0});
				}
			}
			// Hand the oldest stores to the SDRAM controller, at most two at a time.
			int issued = 0;
			for(size_t i = 0; i < sb.size() && issued < 2; ++i)
			{
				StoreEntry &e = sb[i];
				if(!e.issued && (i + 1 < sb.size() || force || cycle - e.cycle >= static_cast<uint64_t>(age)))
				{
					e.issued = true;
					sd.q[STORE].push_back({STORE, e.lo & ~1u, static_cast<int>(((e.hi + 1) / 2) - e.lo / 2), true, sd.t + 2, e.id});
				}
				issued += e.issued;
			}

			uint32_t pc = CPU_SIGNAL(lastStagePc);
			if(CPU_SIGNAL(lastStageIsFiring))
			{
				uint32_t in = CPU_SIGNAL(lastStageInstruction);
				if(pc >= 0x10000)
				{
					++insns;
					if(profiling) { auto &e = prof[pc]; ++e.n; e.cyc += cycle - lastRetire; }
					if(tree)
					{
						// A frame ends when its return address is reached, however that happens.
						if(called) { frames.push_back({pc, back, cycle}); ++active[pc]; called = false; }
						else while(!frames.empty() && frames.back().back == pc) leave();
						// The core reports short instructions expanded; the length is in memory.
						if(((in & 0x7F) == 0x6F || (in & 0x7F) == 0x67) && (in >> 7 & 31) == 1)
						{ called = true; back = pc + ((mem[pc] & 3) != 3 ? 2 : 4); }
					}
					int op = in & 0x7F;
					if(op == 0x03 || op == 0x07) ++loads;
					else if(op == 0x23 || op == 0x27) ++stores;
					else if(op == 0x2F) { printf("ATOMIC instruction at %08x\n", pc); finish(); return 2; }
					else if((in & 0xFFFFF) == 0x02013)
					{
						int id = in >> 20;
						if(marks) fprintf(marks, "M %d %lu %lu %lu %lu %lu %lu %.0f %lu %lu %lu %lu\n", id, insns, loads, stores, nI, nD, cycle, simNs, latI, latD, storeStall, calls);
						if(profFrom) { if(id == profFrom) profiling = true; else if(id == (profFrom == 12 ? 13 : 12) || id == 10) profiling = false; }
						if(id == 10 && maxSteps && ++steps > maxSteps) { finish(); return 0; }
					}
				}
				else ++handler;
				lastRetire = cycle;
			}
			if(exited) { finish(); return exitCode; }
			if(cycle - lastRetire > 200000) { printf("HANG at pc %08x\n", pc); finish(); return 3; }
			if(maxCycles && cycle >= maxCycles) { finish(); return 0; }
		}
		cpu->clk = 1;
		cpu->eval();
	}
}
