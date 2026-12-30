// Cache what-ifs on an address trace (trace.c). Reads per step: refills of each kind.
// Usage: cachesim <trace> <steps>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <list>
#include <unordered_map>
#include <string>
using namespace std;
struct Rec { uint32_t a, k; };
struct Cache { // round-robin like VexRiscv, or LRU
	unsigned sh, sets, ways; bool lru; vector<uint32_t> tag; vector<uint64_t> st; vector<uint8_t> rr; uint64_t t = 0; unsigned ctr = 0;
	Cache(unsigned bytes, unsigned line, unsigned w, bool l) : sh(__builtin_ctz(line)), sets(bytes / line / w), ways(w), lru(l), tag(bytes / line, ~0u), st(bytes / line), rr(sets) {}
	bool look(uint32_t a, bool fill, uint32_t *victim = nullptr)
	{
		uint32_t l = a >> sh; unsigned s = l % sets * ways; ++t;
		for(unsigned w = 0; w < ways; ++w) if(tag[s + w] == l) { st[s + w] = t; return true; }
		if(!fill) return false;
		unsigned v = 0;
		if(lru) { for(unsigned w = 1; w < ways; ++w) if(st[s + w] < st[s + v]) v = w; } else v = ctr++ % ways;
		if(victim) *victim = tag[s + v];
		tag[s + v] = l; st[s + v] = t; return false;
	}
};
struct Full { // fully associative LRU
	size_t n; list<uint32_t> q; unordered_map<uint32_t, list<uint32_t>::iterator> m; Full(size_t c) : n(c) {}
	bool look(uint32_t l, bool fill = true)
	{
		auto it = m.find(l);
		if(it != m.end()) { q.splice(q.begin(), q, it->second); return true; }
		if(!fill) return false;
		q.push_front(l); m[l] = q.begin(); if(q.size() > n) { m.erase(q.back()); q.pop_back(); }
		return false;
	}
	void drop(uint32_t l) { auto it = m.find(l); if(it != m.end()) { q.erase(it->second); m.erase(it); } }
};
int main(int c, char **v)
{
	FILE *f = fopen(v[1], "rb"); double steps = atof(v[2]); vector<Rec> r; Rec b[4096]; size_t n;
	while((n = fread(b, 8, 4096, f))) r.insert(r.end(), b, b + n);
	auto code = [&](auto &&fn) { for(auto &x : r) if(!(x.k >> 28)) for(uint32_t l = x.a >> 5; l <= (x.a + x.k - 1) >> 5; ++l) fn(l); };
	auto data = [&](auto &&fn) { for(auto &x : r) if(x.k >> 28 == 1 || x.k >> 28 == 2) fn(x.a, x.k >> 28 == 2); };
	uint64_t insnBytes = 0; for(auto &x : r) if(!(x.k >> 28)) insnBytes += x.k;
	printf("%s: %.0f KB of code run per step\n", v[1], insnBytes / steps / 1024);
	auto icase = [&](const char *name, unsigned kb, unsigned w, bool lru) { Cache C(kb * 1024, 32, w, lru); uint64_t m = 0; code([&](uint32_t l) { m += !C.look(l << 5, true); }); printf("  I %-26s %7.0f refills/step\n", name, m / steps); };
	icase("8 KB 2-way", 8, 2, false); icase("16 KB 2-way (now)", 16, 2, false); icase("16 KB 2-way LRU", 16, 2, true); icase("16 KB 4-way LRU", 16, 4, true); icase("32 KB 2-way", 32, 2, false);
	{ Full F(512); uint64_t m = 0; code([&](uint32_t l) { m += !F.look(l); }); printf("  I %-26s %7.0f\n", "16 KB fully assoc. LRU", m / steps); }
	for(int depth : {1, 2, 4}) // sequential stream buffer: after a miss the next lines are fetched too
	{
		Cache C(16384, 32, 2, false); uint64_t m = 0, hit = 0, fetched = 0; vector<uint32_t> buf;
		code([&](uint32_t l) {
			if(C.look(l << 5, true)) return;
			size_t i = 0; for(; i < buf.size(); ++i) if(buf[i] == l) break;
			if(i < buf.size()) { ++hit; buf.erase(buf.begin(), buf.begin() + i + 1); }
			else { ++m; buf.clear(); }
			while((int)buf.size() < depth) { buf.push_back((buf.empty() ? l : buf.back()) + 1); ++fetched; }
		});
		printf("  I next-line buffer, %d line%s    %7.0f full waits, %7.0f from the buffer, %7.0f lines fetched ahead\n", depth, depth > 1 ? "s" : " ", m / steps, hit / steps, fetched / steps);
	}
	auto dcase = [&](const char *name, unsigned kb, unsigned line, unsigned w, bool lru) { Cache C(kb * 1024, line, w, lru); uint64_t m = 0; data([&](uint32_t a, bool wr) { if(!C.look(a, !wr) && !wr) ++m; }); printf("  D %-26s %7.0f refills/step\n", name, m / steps); };
	dcase("8 KB 2-way", 8, 32, 2, false); dcase("16 KB 2-way (now)", 16, 32, 2, false); dcase("16 KB 2-way LRU", 16, 32, 2, true); dcase("16 KB 4-way LRU", 16, 32, 4, true); dcase("16 KB 2-way, 64-byte lines", 16, 64, 2, false); dcase("32 KB 2-way", 32, 32, 2, false);
	for(int kb : {4, 8, 16, 32}) // second level for both, filled by every refill
	{
		Cache I(16384, 32, 2, false), D(16384, 32, 2, false), L(kb * 1024, 32, 2, true); Full V(kb * 32); uint64_t im = 0, dm = 0, il = 0, dl = 0, iv = 0, dv = 0; uint32_t vic;
		for(auto &x : r)
		{
			unsigned k = x.k >> 28;
			if(k == 0) for(uint32_t l = x.a >> 5; l <= (x.a + x.k - 1) >> 5; ++l) { vic = ~0u; if(!I.look(l << 5, true, &vic)) { ++im; il += L.look(l << 5, true); iv += V.look(l, false); V.drop(l); if(vic != ~0u) V.look(vic); } }
			if(k == 1) { vic = ~0u; if(!D.look(x.a, true, &vic)) { ++dm; dl += L.look(x.a, true); dv += V.look(x.a >> 5, false); V.drop(x.a >> 5); if(vic != ~0u) V.look(vic); } }
		}
		printf("  L2 %2d KB: hits I %4.1f %%, D %4.1f %%; as victim cache: I %4.1f %%, D %4.1f %%\n", kb, 100. * il / im, 100. * dl / dm, 100. * iv / im, 100. * dv / dm);
	}
}
