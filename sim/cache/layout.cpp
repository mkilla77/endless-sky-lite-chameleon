// Search for an order of the hot functions that causes few instruction cache refills.
// Usage: layout <symbols: "addr size name" in hex, sorted> <seconds> <threads> <out: order file> <train trace,...> <test trace,...>
// Cost of a trace = clocks lost in refills: a line from memory 31, a line from the read-ahead
// buffer 10 (tb.cpp, ipre=1); PRE=0 in the environment turns that buffer off.
// BASE=<hex>: address of the first ordered function (only its place in the 8 KB of a way matters).
// 16 KB, 2 ways, 32-byte lines, round-robin replacement as in VexRiscv.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
using namespace std;
struct Fn { uint32_t addr, size; string name; };
struct Range { uint16_t f; uint16_t len; uint32_t off; };
static vector<Fn> fn; static vector<uint32_t> origin; static bool pre = true;
static vector<string> split(const string &s) { vector<string> r; stringstream i(s); string t; while(getline(i, t, ',')) r.push_back(t); return r; }
static int find(uint32_t a) { int i = upper_bound(origin.begin(), origin.end(), a) - origin.begin() - 1; return i >= 0 && a < fn[i].addr + fn[i].size ? i : -1; }
static vector<Range> read(const string &p, vector<uint64_t> &heat, uint64_t &lost)
{
	vector<Range> r; FILE *f = fopen(p.c_str(), "rb"); if(!f) { perror(p.c_str()); exit(1); }
	uint32_t b[8192]; size_t n; uint32_t end = 0;
	while((n = fread(b, 8, 4096, f))) for(size_t i = 0; i < n; ++i)
	{
		uint32_t a = b[2 * i], k = b[2 * i + 1]; if(k >> 28) continue;
		int g = find(a); if(g < 0) { ++lost; continue; }
		++heat[g];
		if(a == end && !r.empty() && r.back().f == g && r.back().len < 60000) r.back().len += k; else r.push_back({(uint16_t)g, (uint16_t)k, a - fn[g].addr});
		end = a + k;
	}
	fclose(f); return r;
}
static double cost(const vector<Range> &t, const vector<uint32_t> &base, uint64_t *full = nullptr, uint64_t *buffered = nullptr)
{
	uint32_t tag[256][2]; for(auto &x : tag) x[0] = x[1] = ~0u;
	unsigned way = 0; uint32_t ahead = ~0u, last = ~0u; uint64_t m = 0, b = 0;
	for(const Range &r : t)
	{
		uint32_t a = base[r.f] + r.off, l = a >> 5, e = (a + r.len - 1) >> 5;
		for(; l <= e; ++l)
		{
			if(l == last) continue;
			last = l; uint32_t *s = tag[l & 255];
			if(s[0] == l || s[1] == l) continue;
			s[way++ & 1] = l;
			if(pre && ahead == l) ++b; else ++m;
			ahead = l + 1;
		}
	}
	if(full) *full = m, *buffered = b;
	return 31. * m + 10. * b;
}
int main(int c, char **v)
{
	if(getenv("PRE")) pre = atoi(getenv("PRE"));
	const uint32_t first = getenv("BASE") ? stoul(getenv("BASE"), 0, 16) : 0x10100;
	{ ifstream i(v[1]); string a, s, n; while(i >> a >> s >> n) { uint32_t x = stoul(a, 0, 16), y = stoul(s, 0, 16); if(!y) continue; if(!fn.empty() && fn.back().addr == x) continue; fn.push_back({x, y, n}); origin.push_back(x); } }
	double seconds = atof(v[2]); int threads = atoi(v[3]);
	vector<uint64_t> heat(fn.size()), none(fn.size()); uint64_t lost = 0;
	vector<vector<Range>> train, test; for(auto &p : split(v[5])) train.push_back(read(p, heat, lost)); for(auto &p : split(v[6])) test.push_back(read(p, none, lost));
	vector<double> w; double total = 0; for(auto &t : train) { total = cost(t, origin); w.push_back(1 / total); } // every trace counts the same
	vector<int> hot; for(size_t i = 0; i < fn.size(); ++i) if(heat[i]) hot.push_back(i);
	uint32_t hotSize = 0; for(int i : hot) hotSize += fn[i].size;
	fprintf(stderr, "%zu functions, %zu run in training (%u KB); %lu blocks outside\n", fn.size(), hot.size(), hotSize / 1024, lost);
	uint32_t top = fn.back().addr + fn.back().size + 65536;
	auto place = [&](const vector<int> &o, vector<uint32_t> &base) { base = origin; for(auto &x : base) x += top; uint32_t a = first; for(int i : o) { base[i] = a; a += (fn[i].size + 1) & ~1u; } };
	auto eval = [&](const vector<int> &o, vector<uint32_t> &base) { place(o, base); double s = 0; for(size_t i = 0; i < train.size(); ++i) s += w[i] * cost(train[i], base); return s / train.size(); };
	auto report = [&](const char *n, const vector<uint32_t> &base) {
		fprintf(stderr, "%-10s", n); for(auto *set : {&train, &test}) { for(auto &t : *set) { uint64_t m, b; double k = cost(t, base, &m, &b); fprintf(stderr, " %5.2f(%lu+%lu)", k / cost(t, origin), m / 10, b / 10); } fprintf(stderr, set == &train ? "  | test:" : "\n"); } };
	report("now", origin);
	// Start: chain functions that follow each other most often (Pettis and Hansen)
	map<pair<int, int>, uint64_t> edge; for(auto &t : train) for(size_t i = 1; i < t.size(); ++i) if(t[i].f != t[i - 1].f) ++edge[minmax(t[i].f, t[i - 1].f)];
	vector<pair<uint64_t, pair<int, int>>> es; for(auto &[k, n] : edge) es.push_back({n, k}); sort(es.rbegin(), es.rend());
	vector<int> chain(fn.size(), -1); vector<vector<int>> ch; for(int i : hot) { chain[i] = ch.size(); ch.push_back({i}); }
	for(auto &[n, k] : es) { int a = chain[k.first], b = chain[k.second]; if(a < 0 || b < 0 || a == b) continue; if(ch[a].size() < ch[b].size()) swap(a, b); for(int x : ch[b]) chain[x] = a; ch[a].insert(ch[a].end(), ch[b].begin(), ch[b].end()); ch[b].clear(); }
	vector<int> best; for(auto &x : ch) best.insert(best.end(), x.begin(), x.end());
	vector<uint32_t> base; double bestCost = eval(best, base); report("chains", base);
	// Annealing, one independent run per thread, the best one wins
	mutex mu; auto t0 = chrono::steady_clock::now(); vector<thread> pool; atomic<uint64_t> evals = 0; vector<int> start = best; double startCost = bestCost;
	vector<vector<int>> near(fn.size()); for(auto &[n, k] : es) if(n >= 4) { near[k.first].push_back(k.second); near[k.second].push_back(k.first); }
	for(int th = 0; th < threads; ++th) pool.emplace_back([&, th] {
		mt19937_64 rng(1234 + th); vector<int> cur = start, own = start; double now = startCost, ownCost = startCost; vector<uint32_t> b;
		vector<double> hw; for(int i : hot) hw.push_back(sqrt((double)heat[i])); discrete_distribution<int> pick(hw.begin(), hw.end()); uniform_real_distribution<double> u(0, 1);
		for(;;)
		{
			double t = chrono::duration<double>(chrono::steady_clock::now() - t0).count() / seconds; if(t >= 1) break;
			double temp = 0.0015 * pow(0.01, t);
			vector<int> n = cur; int f = hot[pick(rng)]; size_t i = std::find(n.begin(), n.end(), f) - n.begin();
			if(u(rng) < .25) { size_t j = rng() % n.size(), len = 1 + rng() % 12; if(i + len > n.size()) len = n.size() - i; vector<int> part(n.begin() + i, n.begin() + i + len); n.erase(n.begin() + i, n.begin() + i + len); j = min(j, n.size()); n.insert(n.begin() + j, part.begin(), part.end()); }
			else if(u(rng) < .3) swap(n[i], n[rng() % n.size()]);
			else { n.erase(n.begin() + i); size_t j = u(rng) < .5 && !near[f].empty() ? std::find(n.begin(), n.end(), near[f][rng() % near[f].size()]) - n.begin() + (rng() & 1) : rng() % (n.size() + 1); j = min(j, n.size()); n.insert(n.begin() + j, f); }
			double k = eval(n, b); ++evals;
			if(k < now || u(rng) < exp((now - k) / temp)) { cur = n; now = k; if(k < ownCost) { ownCost = k; own = n; } }
		}
		lock_guard<mutex> l(mu); if(ownCost < bestCost) { bestCost = ownCost; best = own; }
	});
	for(auto &t : pool) t.join();
	eval(best, base); report("searched", base); fprintf(stderr, "%lu layouts tried\n", evals.load());
	ofstream o(v[4]); for(int i : best) o << fn[i].name << "\n";
}
