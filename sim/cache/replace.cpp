// Misses per step of a 16 KB, 2-way, 32-byte-line cache for different replacement rules.
// Usage: replace <trace> <steps>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace std;
struct Rec { uint32_t a, k; };
int main(int c, char **v)
{
	FILE *f = fopen(v[1], "rb"); double steps = atof(v[2]); vector<Rec> r; Rec b[4096]; size_t n;
	while((n = fread(b, 8, 4096, f))) r.insert(r.end(), b, b + n);
	const char *name[] = {"random", "first in, first out", "least recently used"};
	for(int rule = 0; rule < 3; ++rule) for(int ways = 2; ways <= 4; ways += 2)
	{
		struct Cache { vector<uint32_t> tag = vector<uint32_t>(512, ~0u), at = vector<uint32_t>(512, 0); uint32_t t = 0, x = 12345, last = ~0u; uint64_t miss = 0; } C[2];
		auto look = [&](Cache &q, uint32_t l, bool fill) {
			unsigned s = l % (512 / ways) * ways; ++q.t;
			for(int w = 0; w < ways; ++w) if(q.tag[s + w] == l) { if(rule == 2) q.at[s + w] = q.t; return; }
			if(!fill) return;
			++q.miss; int w = 0;
			if(rule) { for(int i = 1; i < ways; ++i) if(q.at[s + i] < q.at[s + w]) w = i; }
			else { q.x ^= q.x << 13; q.x ^= q.x >> 17; q.x ^= q.x << 5; w = q.x % ways; }
			q.tag[s + w] = l; q.at[s + w] = q.t;
		};
		for(const Rec &e : r)
		{
			unsigned k = e.k >> 28;
			if(!k) { for(uint32_t l = e.a >> 5; l <= (e.a + (e.k & 0xFFFFFFF) - 1) >> 5; ++l) look(C[0], l, true); }
			else if(k <= 2) look(C[1], e.a >> 5, k == 1);
		}
		printf("%-20s %d ways: code %6.0f  data %6.0f\n", name[rule], ways, C[0].miss / steps, C[1].miss / steps);
	}
}
