// A blitter in software, written from the comment in gfx/rtl/blitter.sv: draws the hardware's command lists. Used by the emulator (emu.cpp) and as the reference
// picture of the chip simulation of the playable game (chip/sim/tb.cpp, state=...). CC0.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include "../../eslite/port/include/PortCut.h"
#include "../../eslite/port/include/BlitRef.h"
namespace soft {
using namespace std; static constexpr int W = 800, H = 600; static constexpr uint32_t MASK = 0x1FFFFFF; static uint8_t *mem; static long words_ = 0; static void (*fault)(const char *, uint32_t, uint32_t);
static uint32_t word(uint32_t a) { uint32_t v; memcpy(&v, mem + (a & MASK), 4); return v; }
static uint32_t mul(uint32_t c, uint32_t k) { return k >= 256 ? c : ((c >> 24) * k >> 8) << 24 | ((c >> 16 & 255) * k >> 8) << 16 | ((c >> 8 & 255) * k >> 8) << 8 | (c & 255) * k >> 8; }
static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
static void plot(uint16_t *fb, int x, int y, uint32_t c) {
	if(!c) return; uint32_t a = c >> 24, o[3] = {c >> 16 & 255, c >> 8 & 255, c & 255}; uint16_t &p = fb[y * W + x];
	if(a != 255) { uint32_t inv = 256 - (a + (a >> 7)), d[3] = {p >> 10 & 31u, p >> 5 & 31u, p & 31u}; for(int i = 0; i < 3; ++i) o[i] = min<uint32_t>(255, o[i] + ((d[i] << 3 | d[i] >> 2) * inv >> 8)); }
	uint32_t e = BAYER[(y & 3) * 4 + (x & 3)] >> 1; for(int i = 0; i < 3; ++i) o[i] = min<uint32_t>(31, (o[i] + e) >> 3); p = o[0] << 10 | o[1] << 5 | o[2];
}
static uint32_t core = 0x26122303; // its build number
static bool pixels = true; // false: only look at the commands and count the time
static bool cutCheck = false; static long cutRings = 0; // --cut: does PortCut::Segment cover all that a piece of a ring draws?
static bool listing = false; // print every command that covers much of the picture (--list)
static double blit(uint32_t at, uint16_t *fb, bool tell) { // returns the time it takes, roughly, in ns
	double cost = 0; uint32_t radius[16] = {}, inverse[16] = {}, alpha[16] = {}; uint32_t p = at; long n = 0;
	for(; ; ++n) {
		const uint32_t h = word(p), op = h & 255, mode = h >> 8 & 255, len = h >> 16 & 255; if(!h) break; if(!len || p >= MASK - 256 || n > 100000) { if(tell) fault("BLITTER: A BROKEN LIST", at, p); break; }
		uint32_t c[64]; for(uint32_t i = 0; i < len && i < 64; ++i) c[i] = word(p + 4 * i); p += 4 * len; if(tell) words_ += len; cost += 300;
		if(listing) { if(op == 1) printf("LIST %4ld fill %08x: %u x %u at %u %u\n", n, c[1], (c[3] & 0xFFFF) - (c[2] & 0xFFFF), (c[3] >> 16) - (c[2] >> 16), c[2] & 0xFFFF, c[2] >> 16); else if(op == 2) { const uint32_t *q = len == 16 ? c + 3 : c + 1; const int w = (q[2] & 0xFFFF) - (q[1] & 0xFFFF), h2 = (q[2] >> 16) - (q[1] >> 16); if(w * h2 > 6000) printf("LIST %4ld box shape %d source %d colour %08x picture %05x size %u x %u: %d x %d at %d %d\n", n, mode & 7, mode >> 4 & 7, q[0], len == 16 ? c[1] & 0xFFFFF : 0, len == 16 ? c[2] & 0xFFFF : 0, len == 16 ? c[2] >> 16 : 0, w, h2, q[1] & 0xFFFF, q[1] >> 16); } else if(op != 6) printf("LIST %4ld command %d, cost so far %.1f ms\n", n, op, cost / 1e6); }
		if(op == 3) { cost += W * H * 5.; if(!pixels) continue; for(int i = 0; i < W * 4; ++i) plot(fb, i % W, i / W, c[1] | 0xFF000000); for(int y = 4; y < H; y += 4) memcpy(fb + y * W, fb, W * 8); }
		else if(op == 1) { if(pixels) for(uint32_t y = c[2] >> 16; y < c[3] >> 16; ++y) for(uint32_t x = c[2] & 0xFFFF; x < (c[3] & 0xFFFF); ++x) plot(fb, x, y, c[1]); cost += 10. * ((c[3] >> 16) - (c[2] >> 16)) * ((c[3] & 0xFFFF) - (c[2] & 0xFFFF)); }
		else if(op == 2) {
			const int shape = mode & 7, src = mode >> 4 & 7; const bool smooth = mode & 128; uint32_t tex = 0, size = 0; uint32_t *q = c + 1; const bool soft = smooth && shape >= 3; if(smooth && tell && (core < 0x26122900 || !shape || src > 1 || (soft && (len != 16 || src)))) fault("BLITTER: A BOX THAT CANNOT BE SMOOTHED", h, p);
			if(len == 16) { tex = c[1]; size = c[2]; q = c + 3; } else if(len != 14) { if(tell) fault("BLITTER: A BOX OF THIS LENGTH", h, p); break; }
			const uint32_t colour = q[0], base = (tex & 0xFFFFF) * 32, across = tex >> 20, pal = (colour & 0xFFFFFF) * 1024, k = colour >> 24 ? colour >> 24 : 256; const int x0 = q[1] & 0xFFFF, y0 = q[1] >> 16, x1 = q[2] & 0xFFFF, y1 = q[2] >> 16, w = size & 0xFFFF, hh = size >> 16;
			if(tell && (x0 >= x1 || y0 >= y1 || x1 > W || y1 > H || (src && shape != 3 && !base))) { fault("BLITTER: A BOX OUTSIDE OR EMPTY", q[1], q[2]); continue; } cost += 10. * (x1 - x0) * (y1 - y0) * (src == 3 ? 2 : 1);
			if(smooth && !soft) { // groups of 8 pixels outside take one clock, all others four clocks a pixel
				const double box = double(x1 - x0) * (y1 - y0), det = fabs(double((int32_t)q[5]) * (int32_t)q[8] - double((int32_t)q[6]) * (int32_t)q[7]), area = shape == 2 ? box : det ? min(box, (double((int32_t)q[10]) - (int32_t)q[9]) * (double((int32_t)q[12]) - (int32_t)q[11]) / det) : box, walked = min(box, area + 8. * (y1 - y0));
				cost += 10. * (4 * walked + (box - walked) / 8 - box); }
			if(!pixels) continue;
			auto texel = [&](int x, int y) { return mem[(base + ((y >> 2) * across + (x >> 3)) * 32 + (y & 3) * 8 + (x & 7)) & MASK]; };
			if(smooth && !soft) {
				if(tell && ((q[5] | q[6] | q[7] | q[8]) & 7)) fault("BLITTER: STEPS THAT ARE NOT MULTIPLES OF 8", h, p); const BlitRef::Samples fa(q[3], q[5], q[7]), fb_(q[4], q[6], q[8]); const int32_t sa[4] = {fa.p, fa.q, fa.p, fa.r}, sb[4] = {fb_.p, fb_.q, fb_.p, fb_.r};
				const int ma = (abs((int32_t)q[7]) >> 17) + 1, mb = (abs((int32_t)q[8]) >> 17) + 1, m0 = (int32_t(q[9]) >> 16) - ma, m1 = (int32_t(q[10]) >> 16) + ma, m2 = (int32_t(q[11]) >> 16) - mb, m3 = (int32_t(q[12]) >> 16) + mb;
				for(int y = y0; y < y1; ++y) { uint32_t A = fa.a + (y - y0) * q[7], B = fb_.a + (y - y0) * q[8]; bool seen = false;
					for(int x = x0; x < x1; ++x) { uint32_t sum[4] = {2, 2, 2, 2};
						if(shape == 2) seen = true; else if(!((x - x0) & 7)) { const int a0 = int32_t(A) >> 16, a1 = int32_t(A + 8 * q[5]) >> 16, b0 = int32_t(B) >> 16, b1 = int32_t(B + 8 * q[6]) >> 16; seen = !((a0 < m0 && a1 < m0) || (a0 > m1 && a1 > m1) || (b0 < m2 && b1 < m2) || (b0 > m3 && b1 > m3)); }
						for(int k = 0; k < 4; A += sa[k], B += sb[k], ++k) { const int32_t a = A, b = B; if(shape == 2 ? !(a >= 0 && b >= 0 && (int64_t)a + b < 65536) : !(a >= (int32_t)q[9] && a < (int32_t)q[10] && b >= (int32_t)q[11] && b < (int32_t)q[12])) continue; if(!seen && tell) { fault("BLITTER: THE LIMITS FOR GROUPS ARE WRONG", at, n); seen = true; } const uint32_t o = src ? word(pal + 4 * texel(a >> 16, b >> 16)) : colour; for(int i = 0; i < 4; ++i) sum[i] += o >> 8 * i & 255; }
						const uint32_t o = sum[0] >> 2 | (sum[1] >> 2) << 8 | (sum[2] >> 2) << 16 | (sum[3] >> 2) << 24; plot(fb, x, y, src ? mul(o, k) : o); } }
				continue; }
			const int32_t A0 = q[3], B0 = q[4], ax = q[5], bx = q[6], ay = q[7], by = q[8], L0 = q[9], L1 = q[10], L2 = q[11], L3 = q[12]; int32_t C = L2, sy = tex, sx = L3;
			PortCut::Box can{0, 0, 1 << 20, 1 << 20}; const int64_t turn = (int64_t(ay) * -bx + int64_t(ax) * by) / 256, along = int64_t(ay) * by + int64_t(ax) * bx; const bool ringTest = cutCheck && shape == 4 && (turn < -100 || (turn < 100000 && along < 0));
			if(ringTest) { auto root = [](uint32_t v) { return v == 0xFFFFFFFFu ? 64000 : (int)llround(std::sqrt((double)v)); }; can = PortCut::Segment(root(L0), root(L1), ay / 16, -ax / 16, by / 16, -bx / 16, (L3 - 256) / 32, ((int32_t)tex - 256) / 32, x1 - x0, y1 - y0); ++cutRings; }
			for(int y = y0; y < y1; ++y) { int32_t A = A0 + (y - y0) * (uint32_t)ay, B = B0 + (y - y0) * (uint32_t)by, D = C, s = sx;
				for(int x = x0; x < x1; ++x, A += (uint32_t)ax, B += (uint32_t)bx, D += (uint32_t)s, s += 512) {
					if(shape == 1 ? !(A >= L0 && A < L1 && B >= L2 && B < L3) : shape == 2 ? !(A >= 0 && B >= 0 && (int64_t)A + B < 65536) : shape >= 3 ? !(D >= L1 && D < L0) || (shape == 4 && !(A <= 0 && B > 0)) || (shape == 5 && B <= 0 && A > 0) : false) continue;
					if(ringTest && (x - x0 < can.x0 || x - x0 >= can.x1 || y - y0 < can.y0 || y - y0 >= can.y1)) fault("THE BOX OF A RING SEGMENT IS TOO SMALL", at, n);
					uint32_t o = colour; if(soft) { const uint32_t e = BlitRef::Edges::Strength(D, L0, L1, size); o = mul(o, e + (e >> 7)); }
					const int u = A >> 16, v = B >> 16;
					if(src == 1) o = mul(word(pal + 4 * texel(u, v)), k); else if(src == 2) { uint32_t a = texel(u, v); o = mul(colour, a + (a >> 7)); }
					else if(src == 3) { auto in = [&](int i, int j) { return i >= 0 && j >= 0 && i < w && j < hh && texel(i, j) >= 128; }; if(!in(u, v) || (in(u - 1, v) && in(u + 1, v) && in(u, v - 1) && in(u, v + 1))) continue; }
					plot(fb, x, y, o); }
				C += (uint32_t)sy; sy += 512; }
		}
		else if(op == 6) { const uint32_t base = (c[1] & 0xFFFFF) * 32, across = c[1] >> 20; const int tx = c[3] & 0xFFFF, ty = c[3] >> 16, x0 = c[4] & 1023, y0 = c[4] >> 10 & 1023, w = (c[4] >> 20 & 63) + 1, hh = (c[4] >> 26) + 1; cost += 10. * w * hh; if(tell && (x0 + w > W || y0 + hh > H)) { fault("BLITTER: TEXT OUTSIDE", c[3], c[4]); continue; } if(!pixels) continue;
			for(int j = 0; j < hh; ++j) for(int i = 0; i < w; ++i) { int x = tx + i, y = ty + j; uint32_t a = mem[(base + ((y >> 2) * across + (x >> 3)) * 32 + (y & 3) * 8 + (x & 7)) & MASK]; if(a) plot(fb, x0 + i, y0 + j, mul(c[2], a + (a >> 7))); } }
		else if(op == 4) { memcpy(radius, c + 1, 64); memcpy(inverse, c + 17, 64); for(int i = 0; i < 16; ++i) alpha[i] = c[33 + i]; }
		else if(op == 5) { const int64_t X = (int32_t)c[3], Y = (int32_t)c[4], scale = (int32_t)c[5]; for(uint32_t i = 0; i < c[2]; ++i) { uint32_t s = word(c[1] * 4 + 4 * i), r = s >> 16; int z = r >> 4 & 15; int64_t cx = X + ((((s & 255) * 16 + (r & 15)) * scale) >> 4), cy = Y + ((((s >> 8 & 255) * 16 + (r >> 8)) * scale) >> 4), R = (int32_t)radius[z]; cost += 100; if(R <= 0) continue; if(!pixels) { cost += 10. * ((R >> 15) + 1) * ((R >> 15) + 1); continue; }
			for(int y = max<int64_t>(0, (cy - R) >> 16); y <= min<int64_t>(H - 1, (cy + R) >> 16); ++y) for(int x = max<int64_t>(0, (cx - R) >> 16); x <= min<int64_t>(W - 1, (cx + R) >> 16); ++x) { int64_t d = llabs(((int64_t)x << 16) + 32768 - cx) + llabs(((int64_t)y << 16) + 32768 - cy); cost += 10; if(d >= R) continue; uint32_t a = min<uint64_t>(255, alpha[z] * (((uint64_t)(R - d) * inverse[z]) >> 16) >> 16); plot(fb, x, y, a * 0x01010101u); } } }
		else { if(tell) fault("BLITTER: AN UNKNOWN COMMAND", h, p); break; }
	}
	if(listing) printf("LIST end: %ld commands, %.1f ms\n", n, cost / 1e6);
	return cost;
}
}
