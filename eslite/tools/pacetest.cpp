// Test of port/include/PortPace.h: a core with given times for steps and drawing. g++ -O2 -std=c++20 -Iport/include tools/pacetest.cpp && ./a.out
#include "PortPace.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
int main()
{
	int bad = 0;
	for(int noise : {0, 15, 40}) for(double s : {2., 5., 9., 11.4, 13.0, 13.5, 14.5, 15.3, 16., 18., 30.}) for(double d : {4., 6.6, 9.})
	{
		srand(1); PortPace p; double t = 0; long steps = 0, pics = 0, flip = 0; int n = 2; double was = 0; double hiccup = 5000; long inHiccup = 0; const double R = 1000 / 60.317;
		while(t < 60000)
		{
			double st = 0; for(int i = 0; i < n; ++i) st += s * (1 + noise / 100. * (rand() % 2001 - 1000) / 1000.);
			if(t > hiccup) hiccup += 5000, st += 40 + 30 * (++inHiccup % 6); // a slow moment every 5 seconds, 40 to 190 ms
			t += st + d; long f = std::max<long>(flip + 2, std::ceil(t / R)); steps += n; ++pics; // the picture goes on the screen with refresh f, at least two after the last
			t = std::max(t, (f - 1) * R); const int took = long(t / R) - long(was / R); was = t; flip = f; n = p.Next(2, took, int(st * 1000), int(d * 1000));
		}
		const double speed = steps / (t / 1000 * 60.317), best = std::min(30.16, 1000 * std::max(1. / (6 * s + d), (1 - s / R) / d)); const bool can = 6 * s + d < 6 * R * .98;
		const bool ok = !can || (speed > .98 && speed < 1.005 && pics / (t / 1000) > best * .74); bad += !ok;
		if(noise == 15 || !ok) printf("noise %2d%% step %4.1f draw %3.1f ms: %4.1f pictures/s (at best %4.1f), speed %.3f, lost %u%s\n", noise, s, d, pics / (t / 1000), best, speed, p.lost, ok ? "" : "   BAD");
	}
	printf(bad ? "%d BAD\n" : "passed\n", bad); return bad != 0;
}
