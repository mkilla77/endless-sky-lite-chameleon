// What would an early restart of cache refills bring? A simple clock model on an address trace.
// Usage: restart <trace> <steps> [clocks per instruction without refills] [clocks to the first word] [clocks per further word]
// The line is read from the word asked for (wrapping). Data accesses during a data refill either wait
// for its end ("simple") or go on when they hit another line or a word that has arrived ("hits go on").
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace std;
struct Rec { uint32_t a, k; };
struct Cache { vector<uint32_t> tag = vector<uint32_t>(512, ~0u); unsigned ctr = 0;
	bool look(uint32_t l, bool fill) { unsigned s = l % 256 * 2; if(tag[s] == l || tag[s + 1] == l) return true; if(fill) tag[s + (ctr++ & 1)] = l; return false; } };
struct Fill { uint32_t line = ~0u; double first = 0, per = 0; unsigned word = 0; double at(uint32_t a) const { return first + per * (((a >> 2) - word) & 7); } double end() const { return first + 7 * per; } };
int main(int c, char **v)
{
	FILE *f = fopen(v[1], "rb"); double steps = atof(v[2]), cpi = c > 3 ? atof(v[3]) : 2.2, first = c > 4 ? atof(v[4]) : 19.5, per = c > 5 ? atof(v[5]) : 1.5;
	vector<Rec> r; Rec b[4096]; size_t n; while((n = fread(b, 8, 4096, f))) r.insert(r.end(), b, b + n);
	double base = 0;
	for(int ahead = 0; ahead < 2; ++ahead) for(int mode = 0; mode < 6; ++mode)
	{
		const bool ie = mode & 1; const int de = mode >> 1; // 0 no, 1 simple, 2 hits go on
		Cache I, D; Fill fi, fd; double t = 0, bus = 0, si = 0, sd = 0; uint32_t next = ~0u; double nextAt = 0;
		for(size_t i = 0; i < r.size(); ++i)
		{
			unsigned k = r[i].k >> 28; if(k) continue;
			size_t m = i + 1; while(m < r.size() && r[m].k >> 28) ++m;
			uint32_t bytes = r[i].k & 0xFFFFFFF; unsigned words = ((r[i].a + bytes - 1) >> 2) - (r[i].a >> 2) + 1; size_t mem = i + 1; double clocks = bytes / 3.3 * cpi / words;
			for(unsigned w = 0; w < words; ++w)
			{
				uint32_t a = ((r[i].a >> 2) + w) << 2, l = a >> 5;
				if(!I.look(l, true))
				{
					double s = max(t, bus), e; 
					if(ahead && next == l) { e = max(t + 9, nextAt + 9); fi = {l, e, 0, a >> 2 & 7}; }		// from the buffer: 8 words, 1 per clock
					else { fi = {l, s + first, per, a >> 2 & 7}; bus = fi.end(); e = ie ? fi.first : fi.end() + 1; }
					if(ahead) { next = l + 1; bus = max(bus, t) + 8 * per; nextAt = bus; }
					si += e - t; t = e;
				}
				else if(ie && l == fi.line && fi.at(a) > t) { si += fi.at(a) - t; t = fi.at(a); }
				t += clocks;
				for(; mem < m && (mem - i) * words <= (w + 1) * (m - i - 1); ++mem)
				{
					unsigned q = r[mem].k >> 28; if(q > 2) continue; uint32_t x = r[mem].a, xl = x >> 5;
					bool hit = D.look(xl, q == 1);
					if(de == 1 && fd.end() > t) { sd += fd.end() - t; t = fd.end(); }
					if(de == 2 && xl == fd.line && fd.at(x) > t) { sd += fd.at(x) - t; t = fd.at(x); }
					if(q == 1 && !hit)
					{
						if(de == 2 && fd.end() > t) { sd += fd.end() - t; t = fd.end(); }
						double s = max(t, bus); fd = {xl, s + first, per, x >> 2 & 7}; bus = fd.end();
						double e = de ? fd.first : fd.end() + 1; sd += e - t; t = e;
					}
				}
			}
			i = m - 1;
		}
		if(!mode && !ahead) base = t;
		printf("read-ahead %d, early code %d, early data %d: %7.1f k clocks/step (%5.1f %%), waits: code %6.1f, data %6.1f\n", ahead, ie, de, t / steps / 1e3, 100 * t / base, si / steps / 1e3, sd / steps / 1e3);
	}
}
