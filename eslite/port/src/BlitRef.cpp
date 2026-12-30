// ES-lite Stage 1b: reference blitter. Integer arithmetic only; see BlitRef.h. CC0.
//
// Command list: 32-bit words. Each command starts with a header word:
//   bits 0-7 op, bits 8-15 mode, bits 16-31 length in words (header included).
// Screen coordinates are 800x600 pixels; a pixel is sampled at its centre.
//
// OP_FILL (4 words): x0|y0<<16, x1|y1<<16 (end exclusive), colour.
// OP_SPRITE (17 words): texture, frame, PAL8: swizzle+1 (0: none) / else colour,
//   x0|y0<<16, x1|y1<<16 (box, end exclusive), U0, V0, dU/dx, dV/dx, dU/dy, dV/dy,
//   Umin, Umax, Vmin, Vmax, alpha (0-256).
//   U, V are texel coordinates in signed 16.16 at the centre of pixel (x0, y0);
//   U(x, y) = U0 + (x - x0) dU/dx + (y - y0) dU/dy, the same for V. A pixel is
//   inside when Umin <= U < Umax and Vmin <= V < Vmax; mode M_TRI instead needs
//   U >= 0, V >= 0 and U + V < 1.0. The texel is (U >> 16, V >> 16).
// OP_RING (12 words): x0|y0<<16, x1|y1<<16, cx, cy (signed, 1/16 pixel),
//   Rout^2, Rin^2 (1/256 pixel^2), d0x, d0y, d1x, d1y (arc start and end
//   directions, +-16384), colour. Mode 0: full ring; 1: arc of at most half a turn;
//   2: arc of more than half a turn. Inside when Rin^2 <= dx^2 + dy^2 < Rout^2 and
//   (mode 1) cross(d0, p) <= 0 and cross(d1, p) > 0, or (mode 2) not
//   (cross(d1, p) <= 0 and cross(d0, p) > 0), where cross(a, p) = ax*py - ay*px.
// OP_STARPARAM (49 words): 16 radii (16.16 pixel), 16 inverse radii (2^32 / r),
//   16 alphas (0-255), indexed by the star's 4-bit size.
// OP_STARS (6 words): first star, count, tx, ty (16.16 pixel), scale (16.16 pixel
//   per world unit). A packed star is x | y<<8 | r<<16 (r: 12 random bits: sub-pixel
//   x = r & 15, size = (r >> 4) & 15, sub-pixel y = r >> 8). Its centre is
//   tx + ((16x + subx) * scale >> 4); it is a diamond: alpha * (R - |dx| - |dy|) / R.
// OP_TEXT (5 words): texture (8-bit coverage), cellX | cellW<<16 (a column range of
//   the texture), x0 | y0<<16 (signed 16-bit: where the cell's top left goes),
//   colour. Copies the cell unscaled (all texture rows), coverage x colour. 7 words: only inside a box, x0 | y0<<16, x1 | y1<<16.
//
// Colours are premultiplied ARGB8888. Blending: dst = src + dst * (256 - a') >> 8 per
// channel in 8 bits, a' = a + (a >> 7); the framebuffer keeps 5 bits per channel
// (8-bit value = v5 << 3 | v5 >> 2) after a 4x4 ordered dither. A colour of 0 writes
// nothing; alpha 255 writes without reading.
#include "BlitRef.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

using namespace std;

namespace {
	const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

	inline uint32_t MulColor(uint32_t c, uint32_t k)
	{
		if(k >= 256)
			return c;
		uint32_t a = ((c >> 24) * k) >> 8;
		uint32_t r = (((c >> 16) & 255) * k) >> 8;
		uint32_t g = (((c >> 8) & 255) * k) >> 8;
		uint32_t b = ((c & 255) * k) >> 8;
		return a << 24 | r << 16 | g << 8 | b;
	}

	inline int Lo(uint32_t w) { return static_cast<int>(w & 0xFFFF); }
	inline int Hi(uint32_t w) { return static_cast<int>(w >> 16); }
}



void BlitRef::Stats::Add(const Stats &o)
{
	frames += o.frames;
	for(int i = 0; i < 8; ++i)
		commands[i] += o.commands[i];
	words += o.words;
	boxPixels += o.boxPixels;
	shapePixels += o.shapePixels;
	fbReads += o.fbReads;
	fbWrites += o.fbWrites;
	texFetches += o.texFetches;
	texMisses += o.texMisses;
	paletteLoads += o.paletteLoads;
	starReads += o.starReads;
}



uint64_t BlitRef::Stats::Bytes() const
{
	return 2 * (fbReads + fbWrites) + 32 * texMisses + 1024 * paletteLoads + 4 * (words + starReads);
}



uint8_t BlitRef::Synth(const Texture &t, int frame, int x, int y)
{
	int64_t w = t.w, h = t.h;
	int64_t dx = 2 * x + 1 - w;
	int64_t dy = 2 * y + 1 - h;
	int64_t r2 = dx * dx * h * h + dy * dy * w * w;
	int64_t full = w * w * h * h;
	if(r2 >= full)
		return 0;
	int q = 255 - static_cast<int>(r2 * 254 / full);
	if(((x + y + frame * 3) >> 2) & 1)
		q ^= 0x10;
	return static_cast<uint8_t>(q ? q : 1);
}



uint8_t BlitRef::Cover(const Texture &t, uint8_t texel)
{
	if(t.art)
		return texel < t.palette.size() && t.palette[texel] >> 31 ? 255 : 0;
	return t.data.empty() ? (texel ? 255 : 0) : texel;
}



bool BlitRef::LoadTables(const string &dir, Tables &tables, vector<uint32_t> &stars)
{
	auto file = [](const string &path) {
		ifstream f(path, ios::binary);
		return vector<uint8_t>(istreambuf_iterator<char>(f), {});
	};
	ifstream tsv(dir + "/textures.tsv");
	string line;
	getline(tsv, line);
	while(getline(tsv, line))
	{
		istringstream in(line);
		Texture t;
		unsigned index, base, w, h, frames, r, g, b;
		int stored, additive, masked;
		if(!(in >> index >> base >> w >> h >> frames >> stored >> additive >> masked >> r >> g >> b))
			return false;
		in.get();
		getline(in, t.name);
		t.base = base;
		t.w = static_cast<uint16_t>(w);
		t.h = static_cast<uint16_t>(h);
		t.frames = static_cast<uint16_t>(frames);
		t.additive = additive;
		t.masked = masked;
		t.r = static_cast<uint8_t>(r);
		t.g = static_cast<uint8_t>(g);
		t.b = static_cast<uint8_t>(b);
		if(stored)
		{
			t.data = file(dir + "/texture_" + to_string(index) + (stored == 2 ? ".art" : ".a8"));
			if(stored == 2)
			{
				// 256 colours, their paint bits, then the texels.
				if(t.data.size() < 1056)
					return false;
				t.art = true;
				t.palette.resize(256);
				memcpy(t.palette.data(), t.data.data(), 1024);
				memcpy(t.paint.data(), t.data.data() + 1024, 32);
				t.data.erase(t.data.begin(), t.data.begin() + 1056);
			}
			if(t.data.size() != static_cast<size_t>(w) * h * frames)
				return false;
		}
		tables.textures.push_back(std::move(t));
	}
	ifstream swizzles(dir + "/swizzles.tsv");
	while(getline(swizzles, line))
	{
		istringstream in(line);
		Swizzle s;
		int whole;
		in >> whole;
		for(int16_t &v : s.m)
			in >> v;
		s.override = whole;
		s.identity = false;
		tables.swizzles.push_back(s);
	}
	vector<uint8_t> bytes = file(dir + "/stars.bin");
	stars.resize(bytes.size() / 4);
	if(!stars.empty())
		memcpy(stars.data(), bytes.data(), stars.size() * 4);
	tables.stars = stars.empty() ? nullptr : stars.data();
	tables.starCount = stars.size();
	return !tables.textures.empty();
}



uint32_t BlitRef::Palette(const Texture &t, const Swizzle *s, int i)
{
	if(!i)
		return 0;
	uint32_t c[4];
	if(t.art)
	{
		uint32_t p = static_cast<size_t>(i) < t.palette.size() ? t.palette[i] : 0;
		c[0] = p >> 16 & 255;
		c[1] = p >> 8 & 255;
		c[2] = p & 255;
		c[3] = p >> 24;
	}
	else if(t.additive)
	{
		uint32_t l2 = static_cast<uint32_t>(i * i);
		c[0] = t.r * l2 / 65025;
		c[1] = t.g * l2 / 65025;
		c[2] = t.b * l2 / 65025;
		c[3] = 0;
	}
	else
	{
		uint32_t a = i < 32 ? i * 8 : 255;
		c[0] = t.r * i / 255 * a / 255;
		c[1] = t.g * i / 255 * a / 255;
		c[2] = t.b * i / 255 * a / 255;
		c[3] = a;
	}
	if(s && !s->identity && (s->override || (t.art ? t.paint[i >> 3] >> (i & 7) & 1 : t.masked && (i & 0x10))))
		return Swizzled(c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2], *s);
	return c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2];
}



uint32_t BlitRef::Swizzled(uint32_t colour, const Swizzle &s)
{
	const int32_t c[4] = {static_cast<int32_t>(colour >> 16 & 255), static_cast<int32_t>(colour >> 8 & 255), static_cast<int32_t>(colour & 255),
		static_cast<int32_t>(colour >> 24)};
	uint32_t o[4];
	for(int j = 0; j < 4; ++j)
	{
		int32_t sum = 128;
		for(int k = 0; k < 4; ++k)
			sum += c[k] * s.m[j * 4 + k];
		o[j] = static_cast<uint32_t>(clamp<int32_t>(sum >> 8, 0, 255));
	}
	return o[3] << 24 | o[0] << 16 | o[1] << 8 | o[2];
}



BlitRef::Blitter::Blitter(const Tables &tables)
	: tables(tables)
{
}



void BlitRef::Blitter::Run(const uint32_t *cmd, size_t words, uint16_t *fb, Stats &stats)
{
	fill(begin(cacheTag), end(cacheTag), 0xFFFFFFFFu);
	paletteKey = -1;
	++stats.frames;
	stats.words += words;
	const uint32_t *end = cmd + words;
	while(cmd < end)
	{
		uint32_t op = *cmd & 255;
		uint32_t length = *cmd >> 16;
		if(!length || cmd + length > end)
		{
			fprintf(stderr, "BlitRef: bad command header %08x\n", *cmd);
			return;
		}
		if(op < 8)
			++stats.commands[op];
		if(op == OP_FILL)
			Fill(cmd, fb, stats);
		else if(op == OP_SPRITE)
			Sprite(cmd, fb, stats);
		else if(op == OP_RING)
			Ring(cmd, fb, stats);
		else if(op == OP_STARPARAM)
		{
			for(int i = 0; i < 16; ++i)
			{
				starRadius[i] = static_cast<int32_t>(cmd[1 + i]);
				starInverse[i] = cmd[17 + i];
				starAlpha[i] = cmd[33 + i];
			}
		}
		else if(op == OP_STARS)
			Stars(cmd, fb, stats);
		else if(op == OP_TEXT)
			Text(cmd, fb, stats);
		cmd += length;
	}
}



uint8_t BlitRef::Blitter::Texel(const Texture &t, int frame, int x, int y, Stats &stats)
{
	++stats.texFetches;
	uint32_t address = t.base + (static_cast<uint32_t>(frame) * t.h + y) * t.w + x;
	uint32_t line = address >> 5;
	uint32_t &tag = cacheTag[line & 127];
	if(tag != line)
	{
		tag = line;
		++stats.texMisses;
	}
	if(!t.data.empty())
		return t.data[(static_cast<size_t>(frame) * t.h + y) * t.w + x];
	return Synth(t, frame, x, y);
}



void BlitRef::Blitter::Plot(uint16_t *fb, int x, int y, uint32_t c, Stats &stats) const
{
	if(!c)
		return;
	uint32_t a = c >> 24;
	uint32_t s[3] = {(c >> 16) & 255, (c >> 8) & 255, c & 255};
	uint16_t &p = fb[y * WIDTH + x];
	uint32_t o[3];
	if(a == 255)
		memcpy(o, s, sizeof(o));
	else
	{
		++stats.fbReads;
		uint32_t inv = 256 - (a + (a >> 7));
		uint32_t d[3] = {(p >> 10) & 31u, (p >> 5) & 31u, p & 31u};
		for(int i = 0; i < 3; ++i)
		{
			uint32_t d8 = d[i] << 3 | d[i] >> 2;
			o[i] = min<uint32_t>(255u, s[i] + ((d8 * inv) >> 8));
		}
	}
	uint32_t dither = BAYER[(y & 3) * 4 + (x & 3)] >> 1;
	for(int i = 0; i < 3; ++i)
		o[i] = min<uint32_t>(31u, (o[i] + dither) >> 3);
	p = static_cast<uint16_t>(o[0] << 10 | o[1] << 5 | o[2]);
	++stats.fbWrites;
}



void BlitRef::Blitter::Fill(const uint32_t *c, uint16_t *fb, Stats &stats)
{
	int x0 = Lo(c[1]), y0 = Hi(c[1]), x1 = min(Lo(c[2]), WIDTH), y1 = min(Hi(c[2]), HEIGHT);
	for(int y = y0; y < y1; ++y)
		for(int x = x0; x < x1; ++x)
		{
			++stats.boxPixels;
			++stats.shapePixels;
			Plot(fb, x, y, c[3], stats);
		}
}



void BlitRef::Blitter::Sprite(const uint32_t *c, uint16_t *fb, Stats &stats)
{
	const bool smooth = c[0] >> 8 & M_SMOOTH;
	uint32_t mode = (c[0] >> 8) & 255 & ~M_SMOOTH;
	bool textured = (mode == M_PAL8 || mode == M_A8 || mode == M_OUTLINE);
	if(textured && c[1] >= tables.textures.size())
		return;
	const Texture *t = textured ? &tables.textures[c[1]] : nullptr;
	int frame = static_cast<int>(c[2]);
	if(t && frame >= t->frames)
		frame %= t->frames;
	uint32_t colour = c[3];
	if(mode == M_PAL8)
	{
		int64_t key = static_cast<int64_t>(c[1]) | static_cast<int64_t>(c[3]) << 32;
		if(key != paletteKey)
		{
			paletteKey = key;
			++stats.paletteLoads;
			const Swizzle *s = (c[3] && c[3] <= tables.swizzles.size()) ? &tables.swizzles[c[3] - 1] : nullptr;
			for(int i = 0; i < 256; ++i)
				palette[i] = BlitRef::Palette(*t, s, i);
		}
	}
	int x0 = Lo(c[4]), y0 = Hi(c[4]), x1 = min(Lo(c[5]), WIDTH), y1 = min(Hi(c[5]), HEIGHT);
	int32_t u0 = static_cast<int32_t>(c[6]), v0 = static_cast<int32_t>(c[7]);
	int32_t dudx = static_cast<int32_t>(c[8]), dvdx = static_cast<int32_t>(c[9]);
	int32_t dudy = static_cast<int32_t>(c[10]), dvdy = static_cast<int32_t>(c[11]);
	int32_t umin = static_cast<int32_t>(c[12]), umax = static_cast<int32_t>(c[13]);
	int32_t vmin = static_cast<int32_t>(c[14]), vmax = static_cast<int32_t>(c[15]);
	uint32_t alpha = c[16];
	if(smooth)
	{
		// The core gets a plain colour with its strength already in it.
		if(mode != M_PAL8)
		{
			colour = MulColor(colour, alpha);
			alpha = 256;
		}
		const Samples a(u0, dudx, dudy), b(v0, dvdx, dvdy);
		dudy &= Samples::STEP;
		dvdy &= Samples::STEP;
		const int32_t au[4] = {a.p, a.q, a.p, a.r}, bv[4] = {b.p, b.q, b.p, b.r};
		for(int y = y0; y < y1; ++y)
		{
			int64_t u = a.a + static_cast<int64_t>(y - y0) * dudy;
			int64_t v = b.a + static_cast<int64_t>(y - y0) * dvdy;
			for(int x = x0; x < x1; ++x)
			{
				++stats.boxPixels;
				uint32_t sum[4] = {2, 2, 2, 2};
				bool any = false;
				for(int k = 0; k < 4; u += au[k], v += bv[k], ++k)
				{
					if(mode == M_TRI ? u < 0 || v < 0 || u + v >= 65536 : u < umin || u >= umax || v < vmin || v >= vmax)
						continue;
					any = true;
					const uint32_t s = mode != M_PAL8 ? colour : palette[Texel(*t, frame, static_cast<int>(u >> 16), static_cast<int>(v >> 16), stats)];
					for(int i = 0; i < 4; ++i)
						sum[i] += s >> (8 * i) & 255;
				}
				if(!any)
					continue;
				++stats.shapePixels;
				Plot(fb, x, y, MulColor(sum[0] >> 2 | (sum[1] >> 2) << 8 | (sum[2] >> 2) << 16 | (sum[3] >> 2) << 24, alpha), stats);
			}
		}
		return;
	}
	for(int y = y0; y < y1; ++y)
	{
		int64_t u = u0 + static_cast<int64_t>(y - y0) * dudy;
		int64_t v = v0 + static_cast<int64_t>(y - y0) * dvdy;
		for(int x = x0; x < x1; ++x, u += dudx, v += dvdx)
		{
			++stats.boxPixels;
			if(mode == M_TRI)
			{
				if(u < 0 || v < 0 || u + v >= 65536)
					continue;
			}
			else if(u < umin || u >= umax || v < vmin || v >= vmax)
				continue;
			++stats.shapePixels;
			int tx = static_cast<int>(u >> 16), ty = static_cast<int>(v >> 16);
			uint32_t out = colour;
			if(mode == M_PAL8)
				out = palette[Texel(*t, frame, tx, ty, stats)];
			else if(mode == M_A8)
			{
				uint32_t a = Texel(*t, frame, tx, ty, stats);
				a = Cover(*t, static_cast<uint8_t>(a));
				out = MulColor(colour, a + (a >> 7));
			}
			else if(mode == M_OUTLINE)
			{
				auto cover = [&](int px, int py) -> uint32_t {
					if(px < 0 || py < 0 || px >= t->w || py >= t->h)
						return 0;
					uint32_t a = Texel(*t, frame, px, py, stats);
					return Cover(*t, static_cast<uint8_t>(a));
				};
				if(cover(tx, ty) < 128)
					continue;
				if(cover(tx - 1, ty) >= 128 && cover(tx + 1, ty) >= 128
						&& cover(tx, ty - 1) >= 128 && cover(tx, ty + 1) >= 128)
					continue;
			}
			Plot(fb, x, y, MulColor(out, alpha), stats);
		}
	}
}



void BlitRef::Blitter::Ring(const uint32_t *c, uint16_t *fb, Stats &stats)
{
	const bool smooth = c[0] >> 8 & M_SMOOTH;
	uint32_t mode = (c[0] >> 8) & 255 & ~M_SMOOTH;
	int x0 = Lo(c[1]), y0 = Hi(c[1]), x1 = min(Lo(c[2]), WIDTH), y1 = min(Hi(c[2]), HEIGHT);
	int64_t cx = static_cast<int32_t>(c[3]), cy = static_cast<int32_t>(c[4]);
	int64_t rout2 = c[5], rin2 = c[6];
	int64_t d0x = static_cast<int32_t>(c[7]), d0y = static_cast<int32_t>(c[8]);
	int64_t d1x = static_cast<int32_t>(c[9]), d1y = static_cast<int32_t>(c[10]);
	for(int y = y0; y < y1; ++y)
	{
		int64_t py = y * 16 + 8 - cy;
		for(int x = x0; x < x1; ++x)
		{
			++stats.boxPixels;
			int64_t px = x * 16 + 8 - cx;
			int64_t d2 = px * px + py * py;
			if(d2 >= rout2 || d2 < rin2)
				continue;
			if(mode)
			{
				int64_t c0 = d0x * py - d0y * px;
				int64_t c1 = d1x * py - d1y * px;
				bool inside = (mode == 1) ? (c0 <= 0 && c1 > 0) : !(c1 <= 0 && c0 > 0);
				if(!inside)
					continue;
			}
			++stats.shapePixels;
			const uint32_t a = smooth ? Edges::Strength(d2, c[5], c[6], c[12]) : 255;
			Plot(fb, x, y, MulColor(c[11], a + (a >> 7)), stats);
		}
	}
}



void BlitRef::Blitter::Stars(const uint32_t *c, uint16_t *fb, Stats &stats)
{
	uint32_t first = c[1], count = c[2];
	int64_t tx = static_cast<int32_t>(c[3]), ty = static_cast<int32_t>(c[4]);
	int64_t scale = static_cast<int32_t>(c[5]);
	if(!tables.stars || first >= tables.starCount)
		return;
	count = min<uint32_t>(count, static_cast<uint32_t>(tables.starCount - first));
	for(uint32_t i = 0; i < count; ++i)
	{
		uint32_t s = tables.stars[first + i];
		++stats.starReads;
		uint32_t r = s >> 16;
		int size = (r >> 4) & 15;
		int64_t cx = tx + (((static_cast<int64_t>(s & 255) * 16 + (r & 15)) * scale) >> 4);
		int64_t cy = ty + (((static_cast<int64_t>((s >> 8) & 255) * 16 + (r >> 8)) * scale) >> 4);
		int64_t radius = starRadius[size];
		if(radius <= 0)
			continue;
		int xa = static_cast<int>(max<int64_t>(0, (cx - radius) >> 16));
		int xb = static_cast<int>(min<int64_t>(WIDTH - 1, (cx + radius) >> 16));
		int ya = static_cast<int>(max<int64_t>(0, (cy - radius) >> 16));
		int yb = static_cast<int>(min<int64_t>(HEIGHT - 1, (cy + radius) >> 16));
		for(int y = ya; y <= yb; ++y)
			for(int x = xa; x <= xb; ++x)
			{
				++stats.boxPixels;
				int64_t d = llabs((static_cast<int64_t>(x) << 16) + 32768 - cx)
					+ llabs((static_cast<int64_t>(y) << 16) + 32768 - cy);
				if(d >= radius)
					continue;
				++stats.shapePixels;
				uint64_t frac = (static_cast<uint64_t>(radius - d) * starInverse[size]) >> 16;
				uint32_t a = static_cast<uint32_t>((starAlpha[size] * frac) >> 16);
				if(a > 255)
					a = 255;
				Plot(fb, x, y, a << 24 | a << 16 | a << 8 | a, stats);
			}
	}
}



void BlitRef::Blitter::Text(const uint32_t *c, uint16_t *fb, Stats &stats)
{
	if(c[1] >= tables.textures.size())
		return;
	const Texture &t = tables.textures[c[1]];
	int cellX = Lo(c[2]), cellW = Hi(c[2]);
	int x0 = static_cast<int16_t>(c[3] & 0xFFFF), y0 = static_cast<int16_t>(c[3] >> 16);
	const bool box = c[0] >> 16 == 7;
	const int boxX0 = box ? Lo(c[5]) : 0, boxY0 = box ? Hi(c[5]) : 0, boxX1 = box ? Lo(c[6]) : WIDTH, boxY1 = box ? Hi(c[6]) : HEIGHT;
	for(int j = 0; j < t.h; ++j)
	{
		int y = y0 + j;
		for(int i = 0; i < cellW; ++i)
		{
			int x = x0 + i;
			++stats.boxPixels;
			if(x < boxX0 || y < boxY0 || x >= boxX1 || y >= boxY1 || cellX + i >= t.w)
				continue;
			uint32_t a = Texel(t, 0, cellX + i, j, stats);
			if(t.data.empty())
				a = a ? 255 : 0;
			if(!a)
				continue;
			++stats.shapePixels;
			Plot(fb, x, y, MulColor(c[4], a + (a >> 7)), stats);
		}
	}
}



bool BlitRef::WriteBmp(const string &path, const uint16_t *fb)
{
	FILE *f = fopen(path.c_str(), "wb");
	if(!f)
		return false;
	const uint32_t imageSize = WIDTH * HEIGHT * 2;
	uint8_t header[54] = {'B', 'M'};
	auto put32 = [&header](int at, uint32_t v) {
		for(int i = 0; i < 4; ++i)
			header[at + i] = static_cast<uint8_t>(v >> (8 * i));
	};
	put32(2, 54 + imageSize);
	put32(10, 54);
	put32(14, 40);
	put32(18, WIDTH);
	put32(22, HEIGHT);
	header[26] = 1;
	header[28] = 16;
	put32(34, imageSize);
	fwrite(header, 1, sizeof(header), f);
	for(int y = HEIGHT - 1; y >= 0; --y)
		fwrite(fb + y * WIDTH, 2, WIDTH, f);
	fclose(f);
	return true;
}
