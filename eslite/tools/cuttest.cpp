// Test of port/include/PortCut.h with random drawing lists, drawn by the blitter in software (board/emu/blit.h):
//   g++ -O2 -std=c++20 tools/cuttest.cpp -o /tmp/cuttest && /tmp/cuttest [lists] [seed]
#include <cstdio>
#include <random>
#include <vector>
#include "../../board/emu/blit.h"
using namespace std;
static long faults = 0;
static void fault(const char *what, uint32_t a, uint32_t b) { if(++faults < 10) printf("FAULT %s %x %x\n", what, a, b); }
int main(int argc, char **argv)
{
	const int lists = argc > 1 ? atoi(argv[1]) : 3000; mt19937 r(argc > 2 ? atoi(argv[2]) : 1);
	auto in = [&](int a, int b) { return a + static_cast<int>(r() % static_cast<unsigned>(b - a + 1)); };
	vector<uint8_t> memory(1 << 25); soft::mem = memory.data(); soft::fault = fault; soft::cutCheck = true;
	for(size_t i = 0; i < 1 << 22; i += 4) { uint32_t v = r(); memcpy(&memory[i], &v, 4); } // pictures and palettes
	constexpr uint32_t LIST = 0x800000; uint32_t *const list = reinterpret_cast<uint32_t *>(&memory[LIST]);
	long shorter = 0, before = 0, after = 0, rings = 0, boxes = 0, small = 0;
	for(int k = 0; k < lists; ++k)
	{
		size_t n = 0; auto put = [&](initializer_list<uint32_t> w) { for(uint32_t v : w) list[n++] = v; };
		auto corner = [&](int &x0, int &y0, int &x1, int &y1) { x0 = in(0, 799); y0 = in(0, 599); x1 = in(x0 + 1, 800); y1 = in(y0 + 1, 600); if(!in(0, 3)) x0 = 0; if(!in(0, 3)) y0 = 0; if(!in(0, 3)) x1 = 800; if(!in(0, 3)) y1 = 600; };
		put({3u | 2u << 16, static_cast<uint32_t>(0xFF000000u | r())});
		for(int c = in(3, 25); c--; )
		{
			int x0, y0, x1, y1; corner(x0, y0, x1, y1); const int what = in(0, 9);
			if(what < 3 && in(0, 1)) { const int side = in(0, 3), at = in(120, 680); // a panel along one side of the screen, as the game has them
				x0 = side == 1 ? at : 0; x1 = side == 0 ? at : 800; y0 = side == 3 ? at * 3 / 4 : 0; y1 = side == 2 ? at * 3 / 4 : 600; put({1u | 4u << 16, static_cast<uint32_t>(0xFF000000u | r()), static_cast<uint32_t>(x0 | y0 << 16), static_cast<uint32_t>(x1 | y1 << 16)}); }
			else if(what < 3) put({1u | 4u << 16, static_cast<uint32_t>(what ? r() : 0xFF000000u | r()), static_cast<uint32_t>(x0 | y0 << 16), static_cast<uint32_t>(x1 | y1 << 16)});
			else if(what == 3) { const int w = in(1, 60), h = in(1, 60), x = in(0, 800 - w), y = in(0, 600 - h); put({6u | 5u << 16, 1000u | 4u << 20, static_cast<uint32_t>(0xFF000000u | r()), static_cast<uint32_t>(in(0, 20) | in(0, 20) << 16), static_cast<uint32_t>(x | y << 10 | (w - 1) << 20) | static_cast<uint32_t>(h - 1) << 26}); }
			else if(what < 7) { // a turned picture or a triangle
				const int shape = in(0, 3) % 3 ? 1 : in(0, 1) * 2; const double z = in(8, 200) / 16., t = in(0, 628) / 100.; const int ax = 65536 / z * cos(t), bx = 65536 / z * sin(t), cx = in(0, 799), cy = in(0, 599);
				auto at = [&](int gx, int gy) { return static_cast<uint32_t>(32 * 65536 - cx * gx - cy * gy + x0 * gx + y0 * gy); };
				put({2u | (shape | (shape == 1 ? 0x10u : 0u)) << 8 | 16u << 16, 64u | 8u << 20, 64u | 64u << 16, shape == 1 ? 100u : static_cast<uint32_t>(r()), static_cast<uint32_t>(x0 | y0 << 16), static_cast<uint32_t>(x1 | y1 << 16),
					at(ax, -bx), at(bx, ax), static_cast<uint32_t>(ax), static_cast<uint32_t>(bx), static_cast<uint32_t>(-bx), static_cast<uint32_t>(ax), 0, 64u << 16, 0, 64u << 16});
			}
			else { // a piece of a ring, as PortRender::EmitRing makes it, with its smaller box
				const double cx = in(-200, 16000) / 16., cy = in(-200, 12000) / 16., ro = in(8, in(0, 3) ? 2000 : 16000) / 16., ri = in(0, 2) ? ro * in(0, 100) / 101. : 0., a0 = in(0, 6283) / 1000., a1 = a0 + (in(0, 4) ? in(2, 3141) / 1000. : in(0, 1) ? 3.14159265 : in(2, 40) / 1000.);
				x0 = max(0, (int)floor(cx - ro)); y0 = max(0, (int)floor(cy - ro)); x1 = min(799, (int)ceil(cx + ro)) + 1; y1 = min(599, (int)ceil(cy + ro)) + 1; if(x0 >= x1 || y0 >= y1) continue;
				const int ro16 = lrint(ro * 16), ri16 = lrint(ri * 16); int px = x0 * 16 + 8 - lrint(cx * 16), py = y0 * 16 + 8 - lrint(cy * 16);
				const int dx0 = lrint(16384 * sin(-a0)), dy0 = lrint(16384 * cos(-a0)), dx1 = lrint(16384 * sin(-a1)), dy1 = lrint(16384 * cos(-a1)); const bool flip = int64_t(dx0) * dy1 - int64_t(dy0) * dx1 > 0;
				const int sx0 = flip ? dx1 : dx0, sy0 = flip ? dy1 : dy0, sx1 = flip ? dx0 : dx1, sy1 = flip ? dy0 : dy1; const uint32_t colour = r();
				auto ring = [&](int bx0, int by0, int bx1, int by1) { const uint32_t p = px + 16 * (bx0 - x0), q = py + 16 * (by0 - y0);
					put({2u | 4u << 8 | 16u << 16, 32 * q + 256, 0, colour, static_cast<uint32_t>(bx0 | by0 << 16), static_cast<uint32_t>(bx1 | by1 << 16), sx0 * q - sy0 * p, sx1 * q - sy1 * p, 0u - 16 * sy0, 0u - 16 * sy1, 16u * sx0, 16u * sx1,
						static_cast<uint32_t>(ro16) * ro16, static_cast<uint32_t>(ri16) * ri16, p * p + q * q, 32 * p + 256}); };
				// Alone: the large and the small box must give the same picture.
				static vector<uint16_t> one(480000), two(480000); fill(one.begin(), one.end(), 0x1234); two = one; const size_t start = n; ring(x0, y0, x1, y1); list[n] = 0; soft::blit(LIST + 4 * start, one.data(), true);
				const PortCut::Box b = PortCut::Segment(ro16, ri16, sx0, sy0, sx1, sy1, px, py, x1 - x0, y1 - y0); n = start; boxes += (x1 - x0) * (y1 - y0);
				if(!b.Empty()) { ring(x0 + b.x0, y0 + b.y0, x0 + b.x1, y0 + b.y1); list[n] = 0; soft::blit(LIST + 4 * start, two.data(), true); small += (b.x1 - b.x0) * (b.y1 - b.y0); }
				if(one != two) fault("A RING SEGMENT IS DIFFERENT", k, c); ++rings;
			}
		}
		list[n] = 0; static vector<uint16_t> one(480000), two(480000); fill(one.begin(), one.end(), 0); fill(two.begin(), two.end(), 0);
		soft::blit(LIST, one.data(), true); const size_t m = PortCut::Hidden(list, n); list[m] = 0; soft::blit(LIST, two.data(), true); shorter += m != n; before += n; after += m;
		if(one != two) fault("THE PICTURE IS DIFFERENT WITHOUT THE HIDDEN PARTS", k, 0);
	}
	printf("%d lists, %ld shorter, words %ld -> %ld; %ld ring segments, their boxes %.0f %% of before; %ld faults\n", lists, shorter, before, after, rings, 100. * small / boxes, faults); return faults != 0;
}
