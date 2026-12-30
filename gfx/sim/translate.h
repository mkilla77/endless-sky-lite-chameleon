// What the game's driver will do for the RTL blitter: put textures, palettes and stars into SDRAM and turn BlitRef commands
// into the hardware's (format: gfx/rtl/blitter.sv). CC0.
#pragma once
#include "../../eslite/port/include/BlitRef.h"
#include <algorithm>
#include <functional>
#include <map>
#include <stdexcept>
#include <vector>

struct Translate {
	const BlitRef::Tables &t; std::function<void(uint32_t, uint8_t)> wr8; std::function<void(uint32_t, uint32_t)> wr32;
	uint32_t palNext, palEnd, texNext, texEnd, starBase;          // byte addresses
	std::map<std::pair<int, int>, uint32_t> tex, pal;             // (texture, coverage?) -> address; (texture, swizzle) -> address
	std::vector<uint32_t> out; long boxes = 0; bool lazy = true, strict = true;

	static uint32_t mul(uint32_t c, uint32_t k) { if(k >= 256) return c; uint32_t r = 0; for(int i = 0; i < 32; i += 8) r |= (((c >> i & 255) * k) >> 8) << i; return r; }
	// The hardware adds up U and V in 32 bits (16.16): over the whole box and 8 pixels to the right they must stay within +-32767 texels.
	// Always true when a sprite is shrunk less than 23 times (23 x (800 + 600) texels).
	static bool fits(const uint32_t *c) {
		int64_t w = std::min<int>(c[5] & 0xFFFF, 800) - int(c[4] & 0xFFFF) + 8, h = std::min<int>(c[5] >> 16, 600) - int(c[4] >> 16); if(w <= 8 || h <= 0) return true;
		for(int i = 0; i < 2; ++i) for(int64_t x : {int64_t(-1), w}) for(int64_t y : {int64_t(-1), h + 1}) { int64_t v = int32_t(c[6 + i]) + x * int32_t(c[8 + i]) + y * int32_t(c[10 + i]); if(v != int32_t(v)) return false; }
		return true;
	}
	// tiles of 8 x 4 texels, 32 bytes each, row by row
	uint32_t texture(int n, bool coverage) { // all frames, one after the other
		const BlitRef::Texture &x = t.textures[n]; coverage &= x.data.empty() || x.art; auto key = std::make_pair(n, int(coverage)); auto it = tex.find(key); if(it != tex.end()) return it->second;
		uint32_t tw = (x.w + 7) / 8, th = (x.h + 3) / 4, base = texNext; texNext += tw * th * 32 * x.frames; if(texNext > texEnd) throw std::runtime_error("texture memory is full");
		for(int f = 0; f < x.frames; ++f) for(int y = 0; y < x.h; ++y) for(int u = 0; u < x.w; ++u) {
			uint8_t v = x.data.empty() ? BlitRef::Synth(x, f, u, y) : x.data[(size_t(f) * x.h + y) * x.w + u];
			if(coverage) v = BlitRef::Cover(x, v);
			wr8(base + ((f * th + y / 4) * tw + u / 8) * 32 + (y & 3) * 8 + (u & 7), v);
		}
		return tex[key] = base;
	}
	uint32_t palette(int n, uint32_t sw) {
		auto key = std::make_pair(n, int(sw)); auto it = pal.find(key); if(it != pal.end()) return it->second;
		uint32_t a = palNext; palNext += 1024; if(palNext > palEnd) throw std::runtime_error("palette memory is full");
		const BlitRef::Swizzle *s = sw && sw <= t.swizzles.size() ? &t.swizzles[sw - 1] : nullptr;
		for(int i = 0; i < 256; ++i) wr32(a + 4 * i, BlitRef::Palette(t.textures[n], s, i));
		return pal[key] = a;
	}
	uint32_t where(int n, bool cov, uint32_t frame = 0) { const auto &x = t.textures[n]; uint32_t p = (x.w + 7) / 8, a = texture(n, cov) + frame % std::max<uint32_t>(1, x.frames) * p * ((x.h + 3) / 4) * 32; return a / 32 | p << 20; }

	void run(const uint32_t *c, size_t words) {
		out.clear(); const uint32_t *param = nullptr; bool loaded = false; // star parameters: sent before the stars that need them, because palettes overwrite them
		for(const uint32_t *e = c + words; c < e; c += *c >> 16) {
			uint32_t op = *c & 255, mode = *c >> 8 & 255; const bool smooth = mode & BlitRef::M_SMOOTH; if(smooth) mode &= ~BlitRef::M_SMOOTH;
			auto lo = [](uint32_t w) { return int(w & 0xFFFF); }; auto hi = [](uint32_t w) { return int(w >> 16); };
			auto head = [&](int o, int shape, int src, int len) { out.push_back(o | shape << 8 | src << 12 | len << 16); ++boxes; };
			if(op == BlitRef::OP_FILL) {
				int x0 = lo(c[1]), y0 = hi(c[1]), x1 = std::min(lo(c[2]), 800), y1 = std::min(hi(c[2]), 600);
				if(x0 >= x1 || y0 >= y1) continue;
				if(lazy && out.empty() && !x0 && !y0 && x1 == 800 && y1 == 600 && c[3] >> 24 == 255) { head(3, 0, 0, 2); out.push_back(c[3]); continue; }
				head(1, 0, 0, 4); out.insert(out.end(), {c[3], uint32_t(x0 | y0 << 16), uint32_t(x1 | y1 << 16)});
			} else if(op == BlitRef::OP_SPRITE) {
				int x0 = lo(c[4]), y0 = hi(c[4]), x1 = std::min(lo(c[5]), 800), y1 = std::min(hi(c[5]), 600); uint32_t alpha = std::min<uint32_t>(c[16], 256);
				if(x0 >= x1 || y0 >= y1 || !alpha) continue;
				if(!fits(c) && strict) throw std::runtime_error("texture coordinates do not fit in 32 bits");
				bool tx = mode == BlitRef::M_PAL8 || mode == BlitRef::M_A8 || mode == BlitRef::M_OUTLINE;
				head(2, mode == BlitRef::M_TRI ? 2 : 1, mode == BlitRef::M_PAL8 ? 1 : mode == BlitRef::M_A8 ? 2 : mode == BlitRef::M_OUTLINE ? 3 : 0, tx ? 16 : 14); if(smooth) out.back() |= 1 << 15;
				if(tx) { out.push_back(where(c[1], mode != BlitRef::M_PAL8, c[2])); out.push_back(t.textures[c[1]].w | t.textures[c[1]].h << 16); }
				if(mode == BlitRef::M_PAL8) loaded = false;
				out.push_back(mode == BlitRef::M_PAL8 ? palette(c[1], c[3]) / 1024 | (alpha & 255) << 24 : mul(c[3], alpha));
				out.push_back(x0 | y0 << 16); out.push_back(x1 | y1 << 16);
				for(int i = 6; i < 16; ++i) out.push_back(c[i]);
				if(smooth) for(size_t i = out.size() - 8; i < out.size() - 4; ++i) out[i] &= BlitRef::Samples::STEP;
			} else if(op == BlitRef::OP_RING) {
				int x0 = lo(c[1]), y0 = hi(c[1]), x1 = std::min(lo(c[2]), 800), y1 = std::min(hi(c[2]), 600);
				if(x0 >= x1 || y0 >= y1) continue;
				int32_t px = x0 * 16 + 8 - int32_t(c[3]), py = y0 * 16 + 8 - int32_t(c[4]), ax = c[7], ay = c[8], bx = c[9], by = c[10];
				head(2, 3 + mode, 0, 16); if(smooth) out.back() |= 1 << 15;
				for(int32_t v : {32 * py + 256, smooth ? int32_t(c[12]) : 0, int32_t(c[11]), x0 | y0 << 16, x1 | y1 << 16, ax * py - ay * px, bx * py - by * px, -16 * ay, -16 * by, 16 * ax, 16 * bx,
						int32_t(c[5]), int32_t(c[6]), px * px + py * py, 32 * px + 256}) out.push_back(uint32_t(v));
			} else if(op == BlitRef::OP_STARPARAM) { param = c; loaded = false; }
			else if(op == BlitRef::OP_STARS) {
				uint32_t first = c[1], n = c[2]; if(first >= t.starCount) continue; n = std::min<uint32_t>(n, uint32_t(t.starCount - first)); if(!n || !param) continue;
				if(!loaded) { head(4, 0, 0, 49); out.insert(out.end(), param + 1, param + 49); loaded = true; }
				head(5, 0, 0, 6); out.insert(out.end(), {starBase / 4 + first, n, c[3], c[4], c[5]});
			} else if(op == BlitRef::OP_TEXT) {
				const BlitRef::Texture &x = t.textures[c[1]]; int cx = lo(c[2]), cw = std::min(hi(c[2]), x.w - cx), x0 = int16_t(c[3] & 0xFFFF), y0 = int16_t(c[3] >> 16);
				int l = std::max(0, -x0), u = std::max(0, -y0), r = std::min(cw, 800 - x0), d = std::min<int>(x.h, 600 - y0); if(l >= r || u >= d) continue;
				if(r - l > 64 || d - u > 64) throw std::runtime_error("character cell above 64 x 64");
				head(6, 0, 0, 5); out.insert(out.end(), {where(c[1], true), c[4], uint32_t((cx + l) | u << 16), uint32_t((x0 + l) | (y0 + u) << 10 | (r - l - 1) << 20 | (d - u - 1) << 26)});
			} else throw std::runtime_error("unknown command");
		}
		out.push_back(0);
	}
};
