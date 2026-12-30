// ES-lite Stage 1b: reference blitter (bit-exact model for the Stage 2 gateware). CC0.
// It runs a command list (32-bit words) into an 800x600 RGB555 framebuffer with
// integer arithmetic only. The command format is described at the top of BlitRef.cpp.
// No ES classes are used here, so the file also builds on a PC.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace BlitRef {
	constexpr int WIDTH = 800;
	constexpr int HEIGHT = 600;

	enum Op : uint32_t { OP_FILL = 1, OP_SPRITE = 2, OP_RING = 3, OP_STARPARAM = 4, OP_STARS = 5, OP_TEXT = 6 };
	// Sprite modes: 8-bit indexed texture + palette; 8-bit coverage texture x colour;
	// solid parallelogram; solid triangle (U + V < 1.0); outline of an 8-bit coverage texture.
	enum Mode : uint32_t { M_PAL8 = 0, M_A8 = 1, M_SOLID = 2, M_TRI = 3, M_OUTLINE = 4 };
	// Added to M_PAL8, M_SOLID or M_TRI: each pixel is the mean of four samples; what lies outside counts as empty.
	constexpr uint32_t M_SMOOTH = 0x80;
	// Added to a ring's mode: soft edges. The colour gets stronger over one pixel around each edge: with the squares of the radii half a pixel
	// farther out (in), the distance to the edge is nearly the difference to the square of the pixel's distance, divided by twice the radius.
	// ro, ri: 1/16 pixels. Only for 1 <= radius < 512 pixels.
	struct Edges {
		uint32_t out, in;   // in place of the squares
		uint32_t how;       // bits 0-17: 2^32 / (the difference that stands for a whole pixel, shifted); 18-19: shift, 0 = 5 to the left, 1 = 2 to the left, 2 = 1 to the right; 20: no inner edge
		static bool Fit(int ro) { return ro >= 16 && ro < 8192; }
		Edges(int ro, int ri) : out(static_cast<uint32_t>((ro + 8) * (ro + 8))), in(ri > 8 ? static_cast<uint32_t>((ri - 8) * (ri - 8)) : 0)
		{
			const uint32_t shift = ro < 128 ? 0 : ro < 1024 ? 1 : 2, whole = static_cast<uint32_t>(ro) * 32, full = shift == 0 ? whole << 5 : shift == 1 ? whole << 2 : whole >> 1;
			const uint32_t inverse = 0xFFFFFFFFu / full;
			how = (inverse > 0x3FFFF ? 0x3FFFF : inverse) | shift << 18 | (ri > 8 ? 0u : 1u << 20);
		}
		// The strength (0-255) of a pixel with this square of its distance.
		static uint32_t Strength(int64_t square, uint32_t out, uint32_t in, uint32_t how)
		{
			const int64_t o = static_cast<int64_t>(out) - square, i = square - static_cast<int64_t>(in);
			if(o <= 0 || i < 0)
				return 0;
			uint64_t d = static_cast<uint64_t>(how >> 20 & 1 || o <= i ? o : i);
			const uint32_t shift = how >> 18 & 3;
			d = shift == 0 ? d << 5 : shift == 1 ? d << 2 : d >> 1;
			d = (d > 0x1FFFF ? 0x1FFFF : d) * (how & 0x3FFFF);
			return d >> 32 ? 255 : static_cast<uint32_t>((d >> 16) * 255 >> 16);
		}
	};
	// The four places in a pixel (a turned square: four different columns and rows), as the core walks along them: from the first one
	// by p, q, p to the others and by r to the first one of the next pixel. For both texture coordinates. The steps are multiples of 8 here.
	struct Samples {
		static constexpr uint32_t STEP = ~7u;
		int32_t a, p, q, r;
		// The value in the middle of the first pixel and its steps to the right and down.
		Samples(uint32_t middle, uint32_t dx, uint32_t dy)
			: a(static_cast<int32_t>(middle - Part(dx, 2) - Part(dx, 3) - Part(dy, 3))), p(Part(dx, 2) + Part(dy, 1)),
			q(Part(dx, 2) + Part(dy, 1) - Part(dy, 0) - Part(dy, 2)), r(Part(dx, 2) - Part(dy, 2)) {}
		static int32_t Part(uint32_t v, int shift) { return static_cast<int32_t>(v & STEP) >> shift; }
	};
	// A texture as the blitter sees it: base address in texture memory (bytes), size,
	// frames (each frame w*h bytes, row-major, frame after frame).
	struct Texture {
		std::string name;
		uint32_t base = 0;
		uint16_t w = 0, h = 0, frames = 1;
		// The animation has "steps" pictures; if the file has fewer (tools/art/mkart.cpp, stored()), one stays for several steps:
		// number of the stored picture = step * perStep / 65536.
		uint16_t steps = 1;
		uint32_t perStep = 65536;
		// Texels: either stored (data, w*h*frames bytes) or synthetic (Stage 1b has no
		// ES images: an ellipse pattern from Synth()).
		std::vector<uint8_t> data;
		bool additive = false;  // synthetic palette: glow (alpha 0) instead of opaque
		bool masked = false;    // synthetic palette: entries with bit 4 set take the swizzle
		uint8_t r = 255, g = 255, b = 255;
		// Real art (tools/art/mkart.cpp; Stage 3d): the texels are numbers of these colours
		// (premultiplied ARGB8888), one bit each tells whether a swizzle changes the colour.
		bool art = false;
		std::vector<uint32_t> palette;
		std::array<uint8_t, 32> paint{};
	};
	// A colour swizzle as an integer 4x4 matrix (8.8 fixed point), column-major like ES.
	struct Swizzle {
		int16_t m[16] = {256, 0, 0, 0, 0, 256, 0, 0, 0, 0, 256, 0, 0, 0, 0, 256};
		bool identity = true;
		bool override = false;  // applies to the whole sprite, mask or not
	};
	struct Tables {
		std::vector<Texture> textures;
		std::vector<Swizzle> swizzles;
		const uint32_t *stars = nullptr;  // packed star list (StarField::portStars)
		size_t starCount = 0;
	};

	// Counters for one or more frames (memory traffic for the SDRAM budget).
	struct Stats {
		uint64_t frames = 0;
		uint64_t commands[8] = {};
		uint64_t words = 0;
		uint64_t boxPixels = 0;      // pixels in the bounding boxes (naive scan)
		uint64_t shapePixels = 0;    // pixels inside the shapes
		uint64_t fbReads = 0;        // framebuffer pixels read (blends)
		uint64_t fbWrites = 0;       // framebuffer pixels written
		uint64_t texFetches = 0;     // texels fetched (outline: 5 per pixel)
		uint64_t texMisses = 0;      // 32-byte texture lines from SDRAM (4 KB direct-mapped cache)
		uint64_t paletteLoads = 0;   // 1 KB palette loads (palette RAM holds the last one)
		uint64_t starReads = 0;      // packed stars read (4 bytes each)
		void Add(const Stats &o);
		// SDRAM bytes moved by the blitter (not counting scan-out).
		uint64_t Bytes() const;
	};

	// Synthetic texel (palette index, 0 = transparent) and palette entry
	// (premultiplied ARGB8888) of a texture, swizzle index or -1.
	uint8_t Synth(const Texture &t, int frame, int x, int y);
	// A texel as coverage: 0 or 255 for synthetic texels and art (alpha of at least a half), itself for stored coverage.
	uint8_t Cover(const Texture &t, uint8_t texel);
	// The tables that PortRender::Report writes: textures.tsv, texture_N.a8 or .art, swizzles.tsv, stars.bin.
	bool LoadTables(const std::string &dir, Tables &tables, std::vector<uint32_t> &stars);
	uint32_t Palette(const Texture &t, const Swizzle *s, int index);
	// One colour (premultiplied ARGB8888) under a swizzle.
	uint32_t Swizzled(uint32_t colour, const Swizzle &s);

	class Blitter {
	public:
		explicit Blitter(const Tables &tables);
		void Run(const uint32_t *cmd, size_t words, uint16_t *fb, Stats &stats);

	private:
		uint8_t Texel(const Texture &t, int frame, int x, int y, Stats &stats);
		void Plot(uint16_t *fb, int x, int y, uint32_t argb, Stats &stats) const;
		void Sprite(const uint32_t *c, uint16_t *fb, Stats &stats);
		void Fill(const uint32_t *c, uint16_t *fb, Stats &stats);
		void Ring(const uint32_t *c, uint16_t *fb, Stats &stats);
		void Stars(const uint32_t *c, uint16_t *fb, Stats &stats);
		void Text(const uint32_t *c, uint16_t *fb, Stats &stats);

	private:
		const Tables &tables;
		uint32_t cacheTag[128];
		int64_t paletteKey = -1;
		uint32_t palette[256] = {};
		int32_t starRadius[16] = {};
		uint32_t starInverse[16] = {};
		uint32_t starAlpha[16] = {};
	};

	// Write the framebuffer as a 16-bit (X1R5G5B5) BMP file.
	bool WriteBmp(const std::string &path, const uint16_t *fb);
}
