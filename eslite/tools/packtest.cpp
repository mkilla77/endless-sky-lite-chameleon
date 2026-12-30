// Work container: g++ -O2 -std=gnu++20 -Iport/include tools/packtest.cpp port/src/PortPack.cpp -o /tmp/packtest && /tmp/packtest FILES...
// PortPack: every file and many made-up texts must come back unchanged; cut or damaged data must never crash.
#include "PortPack.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
using namespace std;
int main(int argc, char **argv)
{
	int bad = 0;
	string all;
	for(int i = 1; i < argc; ++i)
	{
		ifstream in(argv[i], ios::binary);
		string t((istreambuf_iterator<char>(in)), {});
		all += t;
		auto a = chrono::steady_clock::now();
		string p = PortPack::Pack(t);
		auto b = chrono::steady_clock::now();
		bad += PortPack::Unpack(p) != t;
		printf("%s: %zu -> %zu, %.2f ms\n", argv[i], t.size(), p.size(), chrono::duration<double, milli>(b - a).count());
	}
	mt19937 r(1);
	for(int n = 0; n < 20000; ++n)
	{
		string t;
		const size_t size = r() % (n % 100 ? 600 : 200000);
		const int letters = 1 + r() % (n % 3 ? 4 : 256);
		if(n % 5 == 4 && all.size() > size)
			t = all.substr(r() % (all.size() - size), size);
		else
			while(t.size() < size)
				t += static_cast<char>(r() % letters);
		string p = PortPack::Pack(t);
		bad += !PortPack::IsPacked(p) && t.size() ? 1 : 0;
		bad += PortPack::Unpack(p) != t;
		// Damage.
		string d = p.substr(0, r() % (p.size() + 1));
		if(d.size() > 8 && r() % 2)
			d[8 + r() % (d.size() - 8)] ^= 1 << r() % 8;
		PortPack::Unpack(d);
	}
	printf("%s: %d wrong\n", bad ? "FAILED" : "OK", bad);
	return bad != 0;
}
