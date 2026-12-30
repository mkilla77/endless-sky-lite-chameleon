// ES-lite Stage 1b: software renderer hooks (see PortRender.h and BlitRef.cpp).
#include "PortRender.h"

#include "BlitRef.h"
#include "Color.h"
#include "Point.h"
#include "PortArt.h"
#include "PortCut.h"
#ifdef ES_HW
#include "PortStore.h"
#include "hwmap.h"
#endif
#include "Swizzle.h"
#include "image/Sprite.h"
#include "text/Font.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <sys/stat.h>

using namespace std;

namespace PortRender {
	bool record = false;
	bool buildLists = true;
	bool allLists = false;
	bool textCache = true;
	bool textBlocks = true;
	unsigned hide = 0;
	int hudEvery = 1;
	int radarEvery = 1;
	string outDir;
	int writeEvery = 1;
	bool commandsOnly = false;
	bool halfArt = false;
	uint32_t waited = 0;
	bool cutHidden = true;
	string shot;
}

namespace {
	// Logical 1024x768 screen around (0, 0) -> 800x600 pixels.
	const double K = 25. / 32.;
	const double CX = 400.;
	const double CY = 300.;
	const double PI_D = 3.14159265358979323846;

	// Nothing is drawn outside this box: the screen, or a clipped area while it is drawn (TargetDraw).
	int clipX0 = 0, clipY0 = 0, clipX1 = 800, clipY1 = 600;
	bool clipped = false;
	// The ring that EmitRing drew last: centre and radii.
	double lastRing[4] = {0., 0., -1., 0.};

	BlitRef::Tables tables;
	map<const Sprite *, uint32_t> spriteTextures;
	map<const Swizzle *, uint32_t> swizzles;
	uint32_t nextBase = 0;

	// The command list: written in place (a vector's insert was a hot spot).
	vector<uint32_t> buffer(1 << 14);
	size_t used = 0;
	uint32_t *Alloc(size_t n)
	{
		if(used + n > buffer.size())
			buffer.resize(max(buffer.size() * 2, used + n));
		uint32_t *w = buffer.data() + used;
		used += n;
		return w;
	}
	vector<uint16_t> framebuffer;
	unique_ptr<BlitRef::Blitter> blitter;
	BlitRef::Stats total;
	uint64_t frames = 0;
	uint64_t words = 0;
	uint64_t maxWords = 0;
	uint64_t perOp[8] = {};
	uint64_t culled = 0;
	int written = 0;

	uint32_t Header(uint32_t op, uint32_t mode, uint32_t length) { return op | mode << 8 | length << 16; }
#ifdef ES_HW
	// Stage 2d: the lists are written in the format of the core's own blitter (gfx/rtl/blitter.sv); BlitRef cannot
	// draw them (gfx/sim/translate.h is the reference for the conversion). Textures and palettes get their place in the
	// core's memory here; what loads them (SD card in the game, the test bench in chip/sim) reads the tables below.
	constexpr uint32_t HW_SCREEN[2] = {HW_SCREEN0, HW_SCREEN1};       // two pictures of 960000 bytes
	constexpr uint32_t HW_PALETTES = HW_POOL, HW_TEXTURES = 0x1F74C00, HW_END = 0x1FF0000;
	constexpr uint32_t BOX = 2, CLEAR = 3, FROM_PALETTE = 1 << 12, FROM_COVERAGE = 2 << 12, FROM_OUTLINE = 3 << 12;
	uint32_t HwHeader(uint32_t bits, uint32_t length) { return bits | length << 16; }
}
extern "C" {
	struct HwTexture {
		uint32_t where;     // address / 32 of the first tile | tiles in a row << 20
		uint32_t size;      // width | height << 16
		uint32_t frame;     // address / 32 from one frame to the next
		uint32_t source;    // number of the texture | 1 << 16: as coverage (0 or 255)
	};
	HwTexture hwTextures[256];
	uint32_t hwTextureCount = 0;
	uint32_t hwPalettes[64];  // number of the texture | swizzle << 16
	uint32_t hwPaletteCount = 0;
	volatile uint32_t hwRun = 0;  // set by the test bench: there is a blitter
	uint32_t hwAsked = 0;         // when it was last looked whether the PC wants a picture
	// See hwmap.h: the picture just begun once more, to a place where it stays until the PC has read it.
	void HwSnapshot(volatile uint32_t *io)
	{
		static void *place = nullptr;
		volatile uint32_t *const ask = reinterpret_cast<volatile uint32_t *>(HW_ASK);
		volatile uint32_t *const answer = reinterpret_cast<volatile uint32_t *>(HW_PICTURE);
#ifdef __riscv
		// The data cache does not see what the PC writes.
		asm volatile(".word 0x0000500F" ::: "memory");
#endif
		if(!*answer)
			*answer = 1;
		if(!*ask)
			return;
		if(*ask == HW_GIVEBACK)
		{
			free(place);
			place = nullptr;
			*answer = 1;
		}
		else
		{
			if(!place)
				place = aligned_alloc(64, 960000);
			if(place)
			{
				while(io[1] & 1) {}
				io[2] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(place));
				io[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer.data()));
				while(io[1] & 1) {}
				*answer = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(place));
			}
		}
		*ask = 0;
	}
	uint32_t hwOverflow = 0;      // textures and palettes that found no room
}
namespace {
	uint8_t hwNormal[256] = {}, hwCoverage[256] = {};
	uint32_t hwNext = HW_TEXTURES;
	const HwTexture *HwFog(uint32_t index);
	// The playable game: pictures come from the card (PortStore.h), fonts lie in the heap.
	struct HwArt {
		const PortArt::Entry *entry = nullptr, *cover = nullptr;
		bool looked = false;
		uint8_t *tiles = nullptr;
	};
	vector<HwArt> hwArt;
	const HwTexture &HwFindArt(uint32_t index, bool coverage)
	{
		if(hwArt.size() < tables.textures.size())
			hwArt.resize(tables.textures.size());
		HwArt &a = hwArt[index];
		BlitRef::Texture &t = tables.textures[index];
		static HwTexture found;
		const uint32_t across = (t.w + 7u) / 8, down = (t.h + 3u) / 4;
		found = {0, static_cast<uint32_t>(t.w) | static_cast<uint32_t>(t.h) << 16, across * down, index};
		if(a.tiles || !t.data.empty())
		{
			if(!a.tiles)
			{
				a.tiles = static_cast<uint8_t *>(aligned_alloc(32, static_cast<size_t>(across) * down * 32 * t.frames));
				for(uint32_t f = 0; f < t.frames; ++f)
					for(uint32_t y = 0; y < t.h; ++y)
						for(uint32_t x = 0; x < t.w; ++x)
							a.tiles[((f * down + y / 4) * across + x / 8) * 32 + (y & 3) * 8 + (x & 7)] = t.data[(f * t.h + y) * t.w + x];
				vector<uint8_t>().swap(t.data);
			}
			found.where = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(a.tiles) / 32) | across << 20;
			return found;
		}
		if(!a.looked)
		{
			a.looked = true;
			a.entry = PortArt::Find(t.name);
			a.cover = PortArt::Find("cover:" + t.name);
		}
		// Without a form of its own (only ships and asteroids have one) the outline comes from the picture.
		const PortArt::Entry *e = coverage && a.cover ? a.cover : a.entry;
		// Under QEMU there is no store: any place will do for the statistics and the compiler's training runs.
		if(const uint32_t at = !e ? 0 : PortStore::Active() ? PortStore::Get(e) : hwRun ? 0 : 0x100000 + PortArt::PIXELS)
			found.where = at / 32 | across << 20;
		return found;
	}
	const HwTexture &HwFind(uint32_t index, bool coverage)
	{
		if(const HwTexture *fog = HwFog(index))
			return *fog;
		if(!PortArt::folder.empty())
			return HwFindArt(index, coverage);
		const BlitRef::Texture &t = tables.textures[index];
		coverage &= t.data.empty() || t.art;
		uint8_t &known = (coverage ? hwCoverage : hwNormal)[index];
		if(!known)
		{
			uint32_t across = (t.w + 7u) / 8, down = (t.h + 3u) / 4;
			if(hwNext + across * down * 32 * t.frames > HW_END)
			{
				// Without a blitter (training runs, statistics) the address does not matter.
				++hwOverflow;
				hwNext = HW_TEXTURES;
			}
			hwTextures[hwTextureCount++] = {hwNext / 32 | across << 20, static_cast<uint32_t>(t.w) | static_cast<uint32_t>(t.h) << 16,
				across * down, index | static_cast<uint32_t>(coverage) << 16};
			hwNext += across * down * 32 * t.frames;
			known = static_cast<uint8_t>(hwTextureCount);
		}
		return hwTextures[known - 1];
	}
	// Colours changed by a swizzle: made when they are needed, in the place of those that were not needed for the longest time.
	uint32_t hwFrame = 4, hwPoolUsed[64] = {}, hwPoolKey[64] = {};
	uint32_t HwPaletteArt(uint32_t index, uint32_t swizzle, uint32_t pixels)
	{
		const uint32_t own = (pixels - (PortArt::PIXELS - PortArt::PALETTE)) / 1024, key = index | swizzle << 16;
		if(!swizzle || swizzle > tables.swizzles.size() || !hwRun)
			return own;
		uint32_t oldest = 0;
		for(uint32_t i = 0; i < 64; ++i)
		{
			if(hwPoolKey[i] == key)
			{
				hwPoolUsed[i] = hwFrame;
				return HW_PALETTES / 1024 + i;
			}
			if(hwPoolUsed[i] < hwPoolUsed[oldest])
				oldest = i;
		}
		if(hwFrame - hwPoolUsed[oldest] < 3)
			return own;
		hwPoolKey[oldest] = key;
		hwPoolUsed[oldest] = hwFrame;
		const uint32_t *from = reinterpret_cast<const uint32_t *>(own * 1024);
		const uint8_t *paint = reinterpret_cast<const uint8_t *>(own * 1024 - PortArt::PALETTE + PortArt::PAINT);
		uint32_t *to = reinterpret_cast<uint32_t *>(HW_PALETTES + oldest * 1024);
		const BlitRef::Swizzle &s = tables.swizzles[swizzle - 1];
		to[0] = 0;
		for(int i = 1; i < 256; ++i)
			to[i] = !s.identity && (s.override || (paint[i >> 3] >> (i & 7) & 1)) ? BlitRef::Swizzled(from[i], s) : from[i];
		return HW_PALETTES / 1024 + oldest;
	}
	// The palette of a texture under a swizzle: address / 1024.
	uint32_t HwPalette(uint32_t index, uint32_t swizzle, uint32_t where)
	{
		if(!PortArt::folder.empty())
			return HwPaletteArt(index, swizzle, (where & 0xFFFFF) * 32);
		static uint8_t plain[256] = {};
		uint32_t key = index | swizzle << 16;
		if(!swizzle && plain[index])
			return HW_PALETTES / 1024 + plain[index] - 1;
		for(uint32_t i = 0; swizzle && i < hwPaletteCount; ++i)
			if(hwPalettes[i] == key)
				return HW_PALETTES / 1024 + i;
		if(hwPaletteCount == 64)
		{
			++hwOverflow;
			hwPaletteCount = 0;
		}
		hwPalettes[hwPaletteCount++] = key;
		if(!swizzle)
			plain[index] = static_cast<uint8_t>(hwPaletteCount);
		return HW_PALETTES / 1024 + hwPaletteCount - 1;
	}
	// A premultiplied colour times alpha / 256.
	uint32_t HwScale(uint32_t c, uint32_t alpha)
	{
		if(alpha >= 256)
			return c;
		uint32_t even = ((c & 0x00FF00FF) * alpha >> 8) & 0x00FF00FF;
		return even | (((c >> 8 & 0x00FF00FF) * alpha) & 0xFF00FF00);
	}
	// The star parameters share the palette's block RAM: they are sent again after a palette was used.
	uint32_t hwStar[48];
	bool hwStarLoaded = false;
	// This picture has a fill that may hide much of what was drawn before it (PortCut.h).
	bool hiding = false;
	vector<uint32_t> otherBuffer(1 << 14);
	uint32_t hwScreen = 0, hwLastFlip = 0;
#endif
	uint32_t Pack(int lo, int hi) { return static_cast<uint32_t>(lo & 0xFFFF) | static_cast<uint32_t>(hi) << 16; }
	// Rounding down, up and to nearest (halves away from zero). floor(), ceil() and lround()
	// are library calls; the FPU does each in one conversion, which saturates.
	template<class T>
	int FloorInt(T v)
	{
#ifdef __riscv
		if constexpr(sizeof(T) == 4)
		{
			int i;
			asm("fcvt.w.s %0, %1, rdn" : "=r"(i) : "f"(v));
			return i;
		}
#endif
		return static_cast<int>(floor(v));
	}
	template<class T>
	int CeilInt(T v)
	{
#ifdef __riscv
		if constexpr(sizeof(T) == 4)
		{
			int i;
			asm("fcvt.w.s %0, %1, rup" : "=r"(i) : "f"(v));
			return i;
		}
#endif
		return static_cast<int>(ceil(v));
	}
	template<class T>
	int RoundInt(T v)
	{
#ifdef __riscv
		if constexpr(sizeof(T) == 4)
		{
			int i;
			asm("fcvt.w.s %0, %1, rmm" : "=r"(i) : "f"(v));
			return i;
		}
#endif
		return static_cast<int>(lround(v));
	}

	// Signed 16.16 (lrint is one conversion instruction). The limits are compared as integers,
	// because an FPU comparison costs more.
	uint32_t Fix(double v)
	{
		constexpr long LIMIT = static_cast<long>(2147483000.);
		long i = lrint(v * 65536.);
		i = i < -LIMIT ? -LIMIT : (i > LIMIT ? LIMIT : i);
		return static_cast<uint32_t>(static_cast<int32_t>(i));
	}
	uint32_t Channel(float v)
	{
		int i = static_cast<int>(v * 255.f + .5f);
		return static_cast<uint32_t>(i < 0 ? 0 : (i > 255 ? 255 : i));
	}
	uint32_t ColorWord(const float *c) { return Channel(c[3]) << 24 | Channel(c[0]) << 16 | Channel(c[1]) << 8 | Channel(c[2]); }
	uint32_t ColorWord(const Color &c) { return ColorWord(c.Get()); }

	uint32_t Hash(const string &s)
	{
		uint32_t h = 2166136261u;
		for(char c : s)
			h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
		return h;
	}

	bool StartsWith(const string &s, const char *prefix) { return s.compare(0, char_traits<char>::length(prefix), prefix) == 0; }

	uint32_t AddTexture(BlitRef::Texture &&t)
	{
		t.base = nextBase;
		nextBase += static_cast<uint32_t>(t.w) * t.h * t.frames;
		nextBase = (nextBase + 31) & ~31u;
		tables.textures.push_back(std::move(t));
		return static_cast<uint32_t>(tables.textures.size() - 1);
	}

	uint32_t SpriteTexture(const Sprite *sprite)
	{
		auto it = spriteTextures.find(sprite);
		if(it != spriteTextures.end())
			return it->second;
		BlitRef::Texture t;
		t.name = sprite->Name();
		t.w = static_cast<uint16_t>(max(1l, min(4096l, lround(sprite->Width()))));
		t.h = static_cast<uint16_t>(max(1l, min(4096l, lround(sprite->Height()))));
		t.frames = static_cast<uint16_t>(max(1, sprite->Frames()));
		t.steps = t.frames;
		t.additive = StartsWith(t.name, "effect/") || StartsWith(t.name, "projectile/");
		t.masked = StartsWith(t.name, "ship/");
		uint32_t h = Hash(t.name);
		t.r = static_cast<uint8_t>(96 + (h & 127));
		t.g = static_cast<uint8_t>(96 + ((h >> 8) & 127));
		t.b = static_cast<uint8_t>(96 + ((h >> 16) & 127));
		if(const PortArt::Entry *art = PortArt::Find(t.name))
		{
			t.w = art->w;
			t.h = art->h;
			t.frames = art->frames;
			t.perStep = (art->frames * 65536u + t.steps - 1) / t.steps;
			t.art = true;
#ifndef ES_HW
			if(!PortArt::Load(*art, t))
				fprintf(stderr, "ERROR the art of %s is damaged\n", t.name.c_str());
#endif
		}
		else if(PortRender::halfArt)
			for(const char *prefix : {"ship/", "planet/", "star/", "effect/", "projectile/", "asteroid/", "hardpoint/"})
				if(StartsWith(t.name, prefix))
				{
					t.w = (t.w + 1) / 2;
					t.h = (t.h + 1) / 2;
				}
		uint32_t index = AddTexture(std::move(t));
		spriteTextures[sprite] = index;
		return index;
	}

	// PAL8 word 3: swizzle index + 1, or 0 for none.
	uint32_t SwizzleWord(const Swizzle *s)
	{
		if(!s || s->IsIdentity())
			return 0;
		auto it = swizzles.find(s);
		if(it != swizzles.end())
			return it->second;
		BlitRef::Swizzle z;
		const float *m = s->MatrixPtr();
		for(int i = 0; i < 16; ++i)
			z.m[i] = static_cast<int16_t>(lround(m[i] * 256.f));
		z.identity = false;
		z.override = s->OverrideMask();
		tables.swizzles.push_back(z);
		uint32_t word = static_cast<uint32_t>(tables.swizzles.size());
		swizzles[s] = word;
		return word;
	}

	// The stored picture for a frame of the animation.
	int FrameIndex(float frame, const BlitRef::Texture &t)
	{
		const int frames = t.steps;
		int f = FloorInt(frame);
		if(f >= 0 && f < frames)
			return static_cast<int>(static_cast<uint32_t>(f) * t.perStep >> 16);
		f %= max(1, frames);
		return static_cast<int>(static_cast<uint32_t>(f < 0 ? f + frames : f) * t.perStep >> 16);
	}

	// Smoothed pictures (four samples in a pixel) take the blitter four clocks for a pixel instead of one. A picture may have
	// so many pixels of them; if there are more, the largest ones are drawn without (HwSmoothLess). The blitter must be ready before the
	// next picture is: whenever it was not, fewer are allowed for a while.
	bool smooth = getenv("SMOOTH"); // on the core: what its build number says
	uint32_t smoothPixels = 0;
#ifdef ES_HW
	constexpr uint32_t SMOOTH = 1 << 15, SMOOTH_MOST = 420000, SMOOTH_CORE = 0x26122900;
	uint32_t smoothAllowed = SMOOTH_MOST;
	// Where the box of a command with samples is, and what it costs.
	uint32_t *HwSmoothBox(uint32_t *c) { return (c[0] & 255) == BOX && (c[0] & SMOOTH) && (c[0] >> 8 & 7) < 3 ? c + (c[0] >> 16 == 16 ? 4 : 2) : nullptr; }
	uint32_t HwPixels(const uint32_t *box) { return ((box[1] & 0xFFFF) - (box[0] & 0xFFFF)) * ((box[1] >> 16) - (box[0] >> 16)); }
	void HwSmoothLess(uint32_t *list, size_t words)
	{
		// One walk over the list; then the largest first, of equal ones the first in the list.
		static vector<pair<uint32_t, uint32_t>> boxes;
		boxes.clear();
		for(size_t i = 0; i < words; i += list[i] >> 16)
			if(uint32_t *box = HwSmoothBox(list + i))
				if(uint32_t pixels = HwPixels(box))
					boxes.emplace_back(pixels, ~static_cast<uint32_t>(i));
		make_heap(boxes.begin(), boxes.end());
		for( ; smoothPixels > smoothAllowed && !boxes.empty(); boxes.pop_back())
		{
			pop_heap(boxes.begin(), boxes.end());
			list[~boxes.back().second] &= ~SMOOTH;
			smoothPixels -= min(smoothPixels, boxes.back().first);
		}
	}
#endif

	// A sprite command for P(s, t) = A + s E1 + t E2 (logical coordinates), with
	// s in [s0, s1) and t in [t0, t1), on a w x h texture (texel units: s w, t h).
	void EmitSprite(uint32_t mode, uint32_t texture, int frame, uint32_t word3,
		double ax, double ay, double e1x, double e1y, double e2x, double e2y,
		double s0, double s1, double t0, double t1, double w, double h, double alpha)
	{
		int alpha256 = RoundInt(max(0., min(1., alpha)) * 256.);
		if(!alpha256 || s1 <= s0 || t1 <= t0)
			return;
		ax = CX + K * ax;
		ay = CY + K * ay;
		e1x *= K;
		e1y *= K;
		e2x *= K;
		e2y *= K;
		double minX, maxX, minY, maxY;
		if(mode == BlitRef::M_TRI)
		{
			double xs[3], ys[3];
			const double cs[3] = {s0, s1, s0};
			const double ct[3] = {t0, t0, t1};
			for(int i = 0; i < 3; ++i)
			{
				xs[i] = ax + cs[i] * e1x + ct[i] * e2x;
				ys[i] = ay + cs[i] * e1y + ct[i] * e2y;
			}
			minX = *min_element(xs, xs + 3);
			maxX = *max_element(xs, xs + 3);
			minY = *min_element(ys, ys + 3);
			maxY = *max_element(ys, ys + 3);
		}
		else
		{
			// The signs tell which of the four corners is the outermost on each side (s0 < s1
			// and t0 < t1). Rounding keeps the order, so this is the same as comparing all four.
			const bool ax0 = e1x >= 0., ax1 = e2x >= 0., ay0 = e1y >= 0., ay1 = e2y >= 0.;
			minX = ax + (ax0 ? s0 : s1) * e1x + (ax1 ? t0 : t1) * e2x;
			maxX = ax + (ax0 ? s1 : s0) * e1x + (ax1 ? t1 : t0) * e2x;
			minY = ay + (ay0 ? s0 : s1) * e1y + (ay1 ? t0 : t1) * e2y;
			maxY = ay + (ay0 ? s1 : s0) * e1y + (ay1 ? t1 : t0) * e2y;
		}
		int x0 = max(clipX0, FloorInt(minX));
		int y0 = max(clipY0, FloorInt(minY));
		int x1 = min(clipX1, CeilInt(maxX));
		int y1 = min(clipY1, CeilInt(maxY));
		double det = e1x * e2y - e2x * e1y;
		if(x0 >= x1 || y0 >= y1 || fabs(det) < 1e-6)
		{
			++culled;
			return;
		}
		double dsdx = e2y / det, dsdy = -e2x / det;
		double dtdx = -e1y / det, dtdy = e1x / det;
		double px = x0 + .5 - ax, py = y0 + .5 - ay;
		double s = dsdx * px + dsdy * py;
		double t = dtdx * px + dtdy * py;
#ifdef ES_HW
		{
			const bool textured = (mode == BlitRef::M_PAL8 || mode == BlitRef::M_A8 || mode == BlitRef::M_OUTLINE);
			HwTexture tex = {};
			if(textured)
			{
				tex = HwFind(texture, mode != BlitRef::M_PAL8);
				// Not in memory yet: the picture is drawn without it.
				if(!(tex.where & 0xFFFFF))
					return;
			}
			// Lines along the screen stay sharp.
			const bool soft = smooth && (mode == BlitRef::M_PAL8 || mode == BlitRef::M_TRI || (mode == BlitRef::M_SOLID && (dsdy != 0. || dtdy == 0.)));
			uint32_t *out = Alloc(textured ? 16 : 14);
			if(textured)
			{
				out[0] = HwHeader(BOX | 1 << 8 | (mode == BlitRef::M_PAL8 ? FROM_PALETTE : mode == BlitRef::M_A8 ? FROM_COVERAGE : FROM_OUTLINE), 16);
				out[1] = tex.where + static_cast<uint32_t>(frame) * tex.frame;
				out[2] = tex.size;
				out += 2;
			}
			else
				out[0] = HwHeader(BOX | (mode == BlitRef::M_TRI ? 2 : 1) << 8, 14);
			if(mode == BlitRef::M_PAL8)
			{
				out[1] = HwPalette(texture, word3, tex.where) | static_cast<uint32_t>(alpha256 & 255) << 24;
				hwStarLoaded = false;
			}
			else
				out[1] = HwScale(word3, alpha256);
			out[2] = Pack(x0, y0);
			out[3] = Pack(x1, y1);
			out[4] = Fix(s * w);
			out[5] = Fix(t * h);
			out[6] = Fix(dsdx * w);
			out[7] = Fix(dtdx * h);
			out[8] = Fix(dsdy * w);
			out[9] = Fix(dtdy * h);
			out[10] = Fix(s0 * w);
			out[11] = Fix(s1 * w);
			out[12] = Fix(t0 * h);
			out[13] = Fix(t1 * h);
			if(soft)
			{
				out[textured ? -2 : 0] |= SMOOTH;
				for(int k = 6; k < 10; ++k)
					out[k] &= BlitRef::Samples::STEP;
				smoothPixels += HwPixels(out + 2);
			}
		}
#else
		{
			uint32_t *out = Alloc(17);
			const bool soft = smooth && (mode == BlitRef::M_PAL8 || mode == BlitRef::M_TRI || (mode == BlitRef::M_SOLID && (dsdy != 0. || dtdy == 0.)));
			out[0] = Header(BlitRef::OP_SPRITE, mode | (soft ? BlitRef::M_SMOOTH : 0), 17);
			out[1] = texture;
			out[2] = static_cast<uint32_t>(frame);
			out[3] = word3;
			out[4] = Pack(x0, y0);
			out[5] = Pack(x1, y1);
			out[6] = Fix(s * w);
			out[7] = Fix(t * h);
			out[8] = Fix(dsdx * w);
			out[9] = Fix(dtdx * h);
			out[10] = Fix(dsdy * w);
			out[11] = Fix(dtdy * h);
			out[12] = Fix(s0 * w);
			out[13] = Fix(s1 * w);
			out[14] = Fix(t0 * h);
			out[15] = Fix(t1 * h);
			out[16] = static_cast<uint32_t>(alpha256);
		}
#endif
	}

	// Wholly beside the picture (logical coordinates)? Found out before anything else is calculated: most of the star map lies there.
	bool Beside(double x0, double x1, double y0, double y1, double margin)
	{
		return CX + K * x1 < clipX0 - margin || CX + K * x0 > clipX1 + margin || CY + K * y1 < clipY0 - margin || CY + K * y0 > clipY1 + margin;
	}

	// A ring or arc around (cx, cy) (logical), from angle a0 to a1 measured as ES's
	// ring shader does (0 at the top for startAngle 0, growing clockwise on screen).
	// sin(x) for any x: reduced to [-pi/2, pi/2], then a degree-11 Taylor polynomial
	// (error below 1e-7; lrint is one conversion instruction).
	double FastSin(double x)
	{
		x -= 2. * PI_D * static_cast<double>(lrint(x * (.5 / PI_D)));
		if(x > .5 * PI_D)
			x = PI_D - x;
		else if(x < -.5 * PI_D)
			x = -PI_D - x;
		double x2 = x * x;
		return x * (1. + x2 * (-1. / 6. + x2 * (1. / 120. + x2 * (-1. / 5040. + x2 * (1. / 362880.
			+ x2 * (-1. / 39916800.))))));
	}

	// The directions of the arc ends, in the order in which a picture asks for them. The next
	// picture mostly asks for the same ones in the same order, so they are read in a row.
	struct Direction {
		double angle = numeric_limits<double>::quiet_NaN();
		int16_t x = 0;
		int16_t y = 0;
	};
	constexpr size_t DIRECTIONS = 512;
	Direction directions[DIRECTIONS];
	size_t nextDirection = 0;

	// The direction in 1.14 fixed point. sin and cos were a hot spot, and ES's 512 KB
	// unit-vector table misses the data cache; a short polynomial is exact to well under one
	// unit of 1/16384.
	const Direction &FindDirection(double angle)
	{
		if(nextDirection == DIRECTIONS)
			nextDirection = 0;
		Direction &d = directions[nextDirection++];
		if(d.angle != angle)
		{
			d.angle = angle;
			d.x = static_cast<int16_t>(lrint(16384. * FastSin(angle)));
			d.y = static_cast<int16_t>(lrint(16384. * FastSin(angle + .5 * PI_D)));
		}
		return d;
	}

	void EmitRing(double cx, double cy, double rout, double rin, uint32_t colour,
		bool full, double startRadians, double a0, double a1)
	{
		// The radar asks for a ring of an undefined radius (NaN) while a ship's zoom is a hair below
		// zero after landing. ES's shader draws nothing then.
		if(!colour || !(rout > 0.))
			return;
		// The segments of one ring come in a row and differ only in their ends.
		double *const last = lastRing;
		static uint32_t shared[6], how = 0;
		static bool soft = false, lastSmooth = false;
#ifdef ES_HW
		static int ringOut = 0, ringIn = 0;
#endif
		static bool lastCulled = false;
		if(cx != last[0] || cy != last[1] || rout != last[2] || rin != last[3] || smooth != lastSmooth)
		{
		lastSmooth = smooth;
		last[0] = cx;
		last[1] = cy;
		last[2] = rout;
		last[3] = rin;
		double x = CX + K * cx, y = CY + K * cy;
		double ro = K * rout, ri = K * max(0., rin);
		int x0 = max(clipX0, FloorInt(x - ro));
		int y0 = max(clipY0, FloorInt(y - ro));
		int x1 = min(clipX1 - 1, CeilInt(x + ro)) + 1;
		int y1 = min(clipY1 - 1, CeilInt(y + ro)) + 1;
		lastCulled = (x0 >= x1 || y0 >= y1 || ro > 4000.);
		if(!lastCulled)
		{
			auto sq = [](double r) {
				uint32_t r16 = static_cast<uint32_t>(RoundInt(r * 16.));
				return r16 < 65536u ? r16 * r16 : 0xFFFFFFFFu;
			};
			shared[0] = Pack(x0, y0);
			shared[1] = Pack(x1, y1);
			shared[2] = static_cast<uint32_t>(RoundInt(x * 16.));
			shared[3] = static_cast<uint32_t>(RoundInt(y * 16.));
			shared[4] = sq(ro);
			shared[5] = sq(ri);
#ifdef ES_HW
			// From the centre to the first pixel, in 1/16 pixels.
			uint32_t px = x0 * 16 + 8 - shared[2], py = y0 * 16 + 8 - shared[3];
			shared[2] = px;
			shared[3] = py;
			ringOut = RoundInt(ro * 16.);
			ringIn = RoundInt(ri * 16.);
#endif
			// Soft edges reach half a pixel farther.
			const int out16 = RoundInt(min(ro, 4000.) * 16.), in16 = RoundInt(min(ri, 4000.) * 16.);
			soft = smooth && BlitRef::Edges::Fit(out16);
			if(soft)
			{
				const BlitRef::Edges e(out16, in16);
				shared[4] = e.out;
				shared[5] = e.in;
				how = e.how;
#ifdef ES_HW
				ringOut += 8;
				ringIn = max(0, ringIn - 8);
#endif
			}
		}
		}
		if(lastCulled)
		{
			++culled;
			return;
		}
		double phi0 = -PI_D - startRadians;
		uint32_t mode = full ? 0 : (a1 - a0 <= PI_D ? 1 : 2);
#ifdef ES_HW
		{
			uint32_t px = shared[2], py = shared[3], from = shared[0], to = shared[1];
			const Direction begin = FindDirection(phi0 + a0), end = FindDirection(phi0 + a1);
			// The energy and fuel rings have many segments: only the part of the ring's box that the segment can reach.
			if(mode == 1 && a1 - a0 > .001)
			{
				const int left = from & 0xFFFF, top = from >> 16;
				const PortCut::Box b = PortCut::Segment(ringOut, ringIn, begin.x, begin.y, end.x, end.y, static_cast<int32_t>(px), static_cast<int32_t>(py),
					static_cast<int>(to & 0xFFFF) - left, static_cast<int>(to >> 16) - top);
				if(b.Empty())
				{
					++culled;
					return;
				}
				px += 16 * b.x0;
				py += 16 * b.y0;
				from = Pack(left + b.x0, top + b.y0);
				to = Pack(left + b.x1, top + b.y1);
			}
			uint32_t *w = Alloc(16);
			w[0] = HwHeader(BOX | (3 + mode) << 8 | (soft ? SMOOTH : 0), 16);
			w[1] = 32 * py + 256;
			w[2] = soft ? how : 0;
			w[3] = colour;
			w[4] = from;
			w[5] = to;
			uint32_t dx = static_cast<int32_t>(begin.x), dy = static_cast<int32_t>(begin.y);
			w[6] = dx * py - dy * px;
			w[8] = 0u - 16 * dy;
			w[10] = 16 * dx;
			dx = static_cast<int32_t>(end.x);
			dy = static_cast<int32_t>(end.y);
			w[7] = dx * py - dy * px;
			w[9] = 0u - 16 * dy;
			w[11] = 16 * dx;
			w[12] = shared[4];
			w[13] = shared[5];
			w[14] = px * px + py * py;
			w[15] = 32 * px + 256;
		}
#else
		{
			uint32_t *w = Alloc(soft ? 13 : 12);
			w[0] = Header(BlitRef::OP_RING, mode | (soft ? BlitRef::M_SMOOTH : 0), soft ? 13 : 12);
			if(soft)
				w[12] = how;
			copy(shared, shared + 6, w + 1);
			const Direction &d0 = FindDirection(phi0 + a0);
			w[7] = static_cast<uint32_t>(static_cast<int32_t>(d0.x));
			w[8] = static_cast<uint32_t>(static_cast<int32_t>(d0.y));
			const Direction &d1 = FindDirection(phi0 + a1);
			w[9] = static_cast<uint32_t>(static_cast<int32_t>(d1.x));
			w[10] = static_cast<uint32_t>(static_cast<int32_t>(d1.y));
			w[11] = colour;
		}
#endif
	}

	// A ring arc given by its start direction (logical, unit) and a sweep.
	void EmitHalfDisc(double cx, double cy, double radius, double ux, double uy, uint32_t colour)
	{
		// The half facing (ux, uy): starts at the direction rotated back by 90 degrees.
		double sx = -uy, sy = ux;
		// ES's angle 0 is the direction (sin(phi0), cos(phi0)) with phi0 = -pi - start.
		double phi = atan2(sx, sy);
		double start = -PI_D - phi;
		EmitRing(cx, cy, radius, 0., colour, false, start, 0., PI_D);
	}

	// The letters, shrunk for 800x600 once for each position in quarters of a pixel across (side by
	// side, 98 letters each) and in eighths of a pixel down (a texture each). So the gaps between letters are even
	// and moving text glides, without any work per picture. In height the letters are fitted so
	// that the small ones begin and end at whole pixels; text that stands still is put there.
	const int GLYPHS = 98;
	const int QUARTERS = 4;
	const int EIGHTHS = 8;
	struct Letters {
		uint32_t texture[EIGHTHS] = {};
		int strip = 0;        // width of the 98 letters
		uint16_t at[GLYPHS] = {};   // where each one begins, and how wide it is
		uint8_t wide[GLYPHS] = {};
		int above = 0;        // rows of a cell above the line the letters stand on
		double line = 0.;     // from the text's y down to that line, in pixels
	};
	map<const Font *, Letters> letters;

	const Letters &FontLetters(const Font *font)
	{
		static const Font *lastFont = nullptr;
		static const Letters *last = nullptr;
		if(font == lastFont)
			return *last;
		Letters &l = letters[font];
		lastFont = font;
		last = &l;
		if(l.strip)
			return l;
		const int sw = font->portAtlasWidth, sh = font->portAtlasHeight, cell = max(1, sw / GLYPHS);
		const uint8_t *from = font->portAtlas.data();
		// The rows of the small x, in the font's picture (two of its points are one of ES's pixels).
		int first = sh, end = 0;
		for(int y = 0; y < sh; ++y)
			for(int x = 0; x < cell; ++x)
				if(!font->portAtlas.empty() && from[static_cast<size_t>(y) * sw + ('x' - ' ') * cell + x] >= 128)
				{
					first = min(first, y);
					end = max(end, y + 1);
				}
		if(first >= end)
		{
			first = 0;
			end = sh;
		}
		const double across = .5 * K, down = max(1., round((end - first) * across)) / (end - first);
		l.line = end * across;
		l.above = CeilInt(end * down);
		for(int g = 0; g < GLYPHS; ++g)
		{
			int ink = 0;
			for(int y = 0; y < sh && !font->portAtlas.empty(); ++y)
				for(int x = ink; x < cell; ++x)
					if(from[static_cast<size_t>(y) * sw + g * cell + x])
						ink = x + 1;
			l.at[g] = static_cast<uint16_t>(l.strip);
			l.wide[g] = static_cast<uint8_t>(max(1, CeilInt(ink * across + (QUARTERS - 1.) / QUARTERS)));
			l.strip += l.wide[g];
		}
		const int height = l.above + CeilInt((sh - end) * down + (EIGHTHS - 1.) / EIGHTHS);
		// Each point is the mean of the area it covers; the strokes are made a little stronger,
		// because they are thinner than a pixel.
		const double STRONGER = 1.2;
		for(int low = 0; low < EIGHTHS; ++low)
		{
			BlitRef::Texture t;
			t.name = "font/" + to_string(font->Height()) + "+" + to_string(low);
			t.w = static_cast<uint16_t>(l.strip * QUARTERS);
			t.h = static_cast<uint16_t>(height);
			t.data.assign(static_cast<size_t>(t.w) * t.h, 0);
			for(int n = 0; n < GLYPHS * QUARTERS && !font->portAtlas.empty(); ++n)
			{
				const int g = n % GLYPHS;
				const double right = n / GLYPHS / static_cast<double>(QUARTERS);
				for(int j = 0; j < height; ++j)
				{
					const double top = j - l.above - low / static_cast<double>(EIGHTHS);
					const double y0 = max(0., end + top / down), y1 = min<double>(sh, end + (top + 1.) / down);
					for(int i = 0; i < l.wide[g]; ++i)
					{
						const double x0 = max(0., (i - right) / across), x1 = min<double>(cell, (i + 1 - right) / across);
						double sum = 0.;
						for(int y = static_cast<int>(y0); y < y1; ++y)
							for(int x = static_cast<int>(x0); x < x1; ++x)
								sum += from[static_cast<size_t>(y) * sw + g * cell + x]
									* (min(y + 1., y1) - max<double>(y, y0)) * (min(x + 1., x1) - max<double>(x, x0));
						t.data[static_cast<size_t>(j) * t.w + n / GLYPHS * l.strip + l.at[g] + i]
							= static_cast<uint8_t>(min(255., sum * across * down * STRONGER + .5));
					}
				}
			}
			l.texture[low] = AddTexture(std::move(t));
		}
		return l;
	}

	// Which text moves? Text that stands still has its line on whole pixels, which is sharpest;
	// text that moves goes by eighths. A string moves if the picture before had it, but not at
	// this place; it stands still again after some pictures at the same place.
	struct Seen {
		uint32_t key = 0;
		uint32_t frame = 0;   // the last picture that had it, plus 2 (0: never)
		uint32_t steady = 0;  // places: pictures until the text stands still, 0 = it does
	};
	constexpr size_t SEEN = 256;
	Seen seenTexts[SEEN][4], seenPlaces[SEEN][4];
	constexpr uint32_t STEADY = 6;
	bool textMoves = false;

	// The entry of a key; if there was none, the oldest of its row, with frame = 0.
	Seen &FindSeen(Seen (&table)[SEEN][4], uint32_t key)
	{
		Seen *row = table[(key ^ key >> 13) % SEEN], *oldest = row;
		for(int i = 0; i < 4; ++i)
		{
			if(row[i].key == key && row[i].frame)
				return row[i];
			if(row[i].frame < oldest->frame)
				oldest = row + i;
		}
		*oldest = Seen();
		oldest->key = key;
		return *oldest;
	}

	bool TextMoves(uint32_t text, uint32_t place)
	{
		const uint32_t now = static_cast<uint32_t>(frames) + 2;
		Seen &t = FindSeen(seenTexts, text), &p = FindSeen(seenPlaces, place);
		if(p.frame + 1 < now)
			p.steady = (t.frame + 1 >= now ? STEADY : 0);
		else if(p.frame != now && p.steady)
			--p.steady;
		t.frame = p.frame = now;
		return p.steady;
	}

	// Text runs: the commands that one Font::DrawAliased call emitted, kept so that the
	// same string drawn at the same place later costs one copy (see TextBegin). The
	// colour words are patched, so a fading message still hits.
	struct TextRun {
		const void *font = nullptr;
		uint64_t extra = 0;
		double x = 0.;
		double y = 0.;
		bool underlines = false;
		bool moves = false;
		bool valid = false;
		string text;
		vector<uint32_t> words;
		// Offsets of the colour words in words.
		vector<uint16_t> colours;
		uint64_t culled = 0;
	};
	constexpr size_t TEXT_RUNS = 512;
	TextRun textRuns[TEXT_RUNS];
	TextRun *recordingRun = nullptr;
	// The run that is being read or written, which DropTexts must not touch.
	const TextRun *inHand = nullptr;
	// TextBegin calls inside a block being recorded, whose TextEnd must not end it.
	int nestedRuns = 0;
	uint64_t blockHits = 0;
	uint64_t blockMisses = 0;
	TextRun reuseSlots[2];
	uint64_t reuseHits = 0;
	// SameBegin: what the kept commands depend on, for how many pictures it has been so, and what they add to smoothPixels.
	TextRun sameRun;
	double sameView[8] = {};
	int sameFor = 0;
	bool sameSmooth = false, sameActive = false;
	uint32_t samePixels = 0;
	// True between a BlockBegin or ReuseBegin that started a recording and its End call.
	bool blockActive = false;
	bool reuseActive = false;
	size_t runStart = 0;
	uint64_t runCulled = 0;
	uint64_t textHits = 0;
	uint64_t textMisses = 0;

	// The bits of a coordinate (a float in the float port).
	template<class T>
	uint64_t Bits(T v)
	{
		uint64_t b = 0;
		memcpy(&b, &v, sizeof(v));
		return b;
	}

	// What was drawn into a RenderBuffer, for TargetDraw.
	enum Keeping : uint16_t { KEEP_GLYPH, KEEP_SPRITE, KEEP_FILL, KEEP_LINE, KEEP_RING, KEEP_POINTER, KEEP_OUTLINE };
	struct Kept {
		uint16_t kind = 0;
		uint16_t glyph = 0;
		const void *what = nullptr;
		float a = 0.f, b = 0.f, c = 0.f;
		float colour[4] = {};
		uint32_t extra = 0;     // the first of the further numbers
	};
	struct Target {
		vector<Kept> ops;
		vector<float> extra;
		vector<const Swizzle *> swizzles;
		// Where it was drawn last, and the pictures until its text stands still.
		double x = 0., y = 0.;
		uint64_t frame = 0;
		uint32_t steady = 0;
	};
	map<const void *, Target> targets;
	Target *target = nullptr;
	float targetHeight = 0.f;

	template<class T>
	float F(T v) { return static_cast<float>(v); }

	void Keep(uint16_t kind, const void *what, float a, float b, float c, const float *colour, initializer_list<float> extra,
		const Swizzle *swizzle = nullptr)
	{
		Kept k;
		k.kind = kind;
		k.what = what;
		k.a = a;
		k.b = b;
		k.c = c;
		if(colour)
			copy(colour, colour + 4, k.colour);
		k.extra = static_cast<uint32_t>(target->extra.size());
		target->extra.insert(target->extra.end(), extra);
		if(kind == KEEP_SPRITE)
		{
			k.glyph = static_cast<uint16_t>(target->swizzles.size());
			target->swizzles.push_back(swizzle);
		}
		target->ops.push_back(k);
	}

	// The fog of the star map: the mask made smooth, one point for 4 x 4 pixels. Two of them, because the blitter may still
	// read one while the next is made.
	constexpr int FOG_W = 200, FOG_H = 150;
	uint32_t fogTexture[2] = {};
	int fogNow = 0;
	bool fogReady = false;
#ifdef ES_HW
	alignas(32) uint8_t fogTiles[2][(FOG_W / 8) * ((FOG_H + 3) / 4) * 32];
	const HwTexture *HwFog(uint32_t index)
	{
		if(!fogReady || (index != fogTexture[0] && index != fogTexture[1]))
			return nullptr;
		static HwTexture t;
		t = {static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fogTiles[index == fogTexture[1]]) / 32) | (FOG_W / 8) << 20,
			FOG_W | FOG_H << 16, 0, index | 1 << 16};
		return &t;
	}
#endif

	// Remember a colour word written at w (if a run is being recorded).
	void RunColour(const uint32_t *w)
	{
		if(recordingRun)
			recordingRun->colours.push_back(static_cast<uint16_t>(w - buffer.data() - runStart));
	}
}



void PortRender::BeginFrame()
{
	if(!record)
		return;
	used = 0;
	nextDirection = 0;
	smoothPixels = 0;
	// The background: an opaque black fill (the core may clear by tile flags instead).
#ifdef ES_HW
	hwStarLoaded = false;
	hiding = false;
	{
		uint32_t *w = Alloc(2);
		w[0] = HwHeader(CLEAR, 2);
		w[1] = 0xFF000000u;
	}
	return;
#endif
	{
		uint32_t *w = Alloc(4);
		w[0] = Header(BlitRef::OP_FILL, 0, 4);
		w[1] = Pack(0, 0);
		w[2] = Pack(800, 600);
		w[3] = 0xFF000000u;
	}
}



void PortRender::Clear()
{
	// All that was drawn so far disappears: begin again. (MenuPanel lies below the pilots' panel, and ES draws both.)
	if(record && !target && !recordingRun)
		BeginFrame();
}



uint64_t PortRender::FrameHash()
{
	uint64_t h = 14695981039346656037ull;
#ifdef ES_HW
	const vector<uint32_t> &buffer = otherBuffer;
#endif
	for(size_t i = 0; i < used; ++i)
	{
		h = (h ^ buffer.data()[i]) * 1099511628211ull;
		h ^= h >> 31;
	}
	return h;
}



void PortRender::EndFrame()
{
	if(!record)
		return;
	++frames;
#ifdef ES_HW
	// What a large panel paints over later need not be drawn.
	if(hiding && cutHidden)
		used = PortCut::Hidden(buffer.data(), used);
	if(smoothPixels > smoothAllowed)
		HwSmoothLess(buffer.data(), used);
	*Alloc(1) = 0;
	--used;
	if(hwRun)
	{
		// The registers of the core (chip/rtl/io.sv). The last picture is finished long ago, if the blitter keeps up:
		// show it, at least two refreshes of the screen after the one before, and draw the new one into the other.
		volatile uint32_t *io = reinterpret_cast<volatile uint32_t *>(0xF0000000u);
		const uint32_t before = io[5];
		// Waiting must not touch the memory: every store goes to the SDRAM chip, and calling the picture store in a tight loop made the
		// blitter three times slower. So it is asked only every 50 microseconds.
		uint32_t asked = before;
		auto breathe = [&]() {
			if(io[5] - asked > 50)
			{
				PortStore::Poll();
				asked = io[5];
			}
		};
		const bool late = io[1] & 1;
		smooth = io[22] >= SMOOTH_CORE && !(io[22] >> 31);
		smoothAllowed = late ? min(smoothAllowed, smoothPixels) / 4 * 3 : min(SMOOTH_MOST, smoothAllowed + 4000);
		while(io[1] & 1)
			breathe();
		while(io[4] - hwLastFlip < 1)
			breathe();
		io[3] = HW_SCREEN[hwScreen];
		while(io[3] & 1)
			breathe();
		waited += io[5] - before;
		hwLastFlip = io[4];
		hwScreen ^= 1;
		io[2] = HW_SCREEN[hwScreen];
		io[1] = reinterpret_cast<uintptr_t>(buffer.data());
		PortStore::Frame();
		++hwFrame;
		if(io[5] - hwAsked > 500000)
		{
			hwAsked = io[5];
			HwSnapshot(io);
		}
	}
	swap(buffer, otherBuffer);
	const uint32_t *commands = otherBuffer.data();
#else
	const uint32_t *commands = buffer.data();
#endif
	words += used;
	maxWords = max<uint64_t>(maxWords, used);
	for(size_t i = 0; i < used; i += max<uint32_t>(1, commands[i] >> 16))
		if((commands[i] & 255) < 8)
			++perOp[commands[i] & 255];
	if(outDir.empty() && shot.empty())
		return;
	if(!blitter)
	{
		if(!outDir.empty())
			mkdir(outDir.c_str(), 0777);
		blitter.reset(new BlitRef::Blitter(tables));
		framebuffer.assign(BlitRef::WIDTH * BlitRef::HEIGHT, 0);
	}
	if(!shot.empty())
	{
#ifndef ES_HW
		BlitRef::Stats stats;
		blitter->Run(commands, used, framebuffer.data(), stats);
		BlitRef::WriteBmp(shot, framebuffer.data());
		printf("SHOT %s: %zu words, %.2f MB\n", shot.c_str(), used, stats.Bytes() / 1e6);
#endif
		shot.clear();
		if(outDir.empty())
			return;
	}
	if(commandsOnly)
	{
		char name[64];
		snprintf(name, sizeof(name), "/frame_%05d.cmd", written++);
		if(FILE *f = fopen((outDir + name).c_str(), "wb"))
		{
			fwrite(commands, 4, used, f);
			fclose(f);
		}
		return;
	}
	BlitRef::Stats stats;
	blitter->Run(commands, used, framebuffer.data(), stats);
	total.Add(stats);
	if(writeEvery > 0 && (frames - 1) % writeEvery == 0)
	{
		char name[64];
		snprintf(name, sizeof(name), "/frame_%05d", written);
		string base = outDir + name;
		BlitRef::WriteBmp(base + ".bmp", framebuffer.data());
		if(FILE *f = fopen((base + ".cmd").c_str(), "wb"))
		{
			fwrite(commands, 4, used, f);
			fclose(f);
		}
		printf("RENDER frame %d: %zu words, %llu box px, %llu shape px, fb rd %llu wr %llu, texels %llu,"
			" lines %llu, palettes %llu -> %.2f MB\n", written, used,
			static_cast<unsigned long long>(stats.boxPixels), static_cast<unsigned long long>(stats.shapePixels),
			static_cast<unsigned long long>(stats.fbReads), static_cast<unsigned long long>(stats.fbWrites),
			static_cast<unsigned long long>(stats.texFetches), static_cast<unsigned long long>(stats.texMisses),
			static_cast<unsigned long long>(stats.paletteLoads), stats.Bytes() / 1e6);
		++written;
	}
}



void PortRender::Report()
{
	if(!record || !frames)
		return;
	double n = static_cast<double>(frames);
	printf("RENDER commands per frame: %.1f fill, %.1f sprite, %.1f text, %.1f ring, %.1f stars; %.0f words mean,"
		" %llu max; %.1f culled; textures %zu (%.2f MB at 8 bit), swizzles %zu\n",
		perOp[1] / n, perOp[2] / n, perOp[6] / n, perOp[3] / n, perOp[5] / n, words / n,
		static_cast<unsigned long long>(maxWords), culled / n, tables.textures.size(), nextBase / 1048576.,
		tables.swizzles.size());
	printf("RENDER text runs per frame: %.1f reused, %.1f built; blocks %.1f reused, %.1f built\n",
		textHits / n, textMisses / n, blockHits / n, blockMisses / n);
#ifdef ES_HW
	printf("RENDER hardware lists: %u textures and %u palettes in %u KB; %u found no room\n", static_cast<unsigned>(hwTextureCount),
		static_cast<unsigned>(hwPaletteCount), static_cast<unsigned>((hwNext - HW_PALETTES) / 1024), static_cast<unsigned>(hwOverflow));
#endif
	if(reuseHits)
		printf("RENDER parts repeated from an earlier frame: %.2f per frame\n", reuseHits / n);
	if(!total.frames && !commandsOnly)
		return;
	if(!commandsOnly)
	{
	double f = static_cast<double>(total.frames);
	double bytes = total.Bytes() / f;
	printf("RENDER per frame (%llu frames): box px %.0f, shape px %.0f, fb reads %.0f, writes %.0f, texels %.0f,"
		" texture lines %.0f, palette loads %.1f, stars %.0f\n", static_cast<unsigned long long>(total.frames),
		total.boxPixels / f, total.shapePixels / f, total.fbReads / f, total.fbWrites / f, total.texFetches / f,
		total.texMisses / f, total.paletteLoads / f, total.starReads / f);
	printf("RENDER SDRAM %.2f MB per frame = %.1f MB/s at 30 fps (+ 57.9 MB/s scan-out at 800x600);"
		" blitter %.1f ms per frame at 1 box pixel per clock and 100 MHz\n",
		bytes / 1e6, bytes * 30. / 1e6, total.boxPixels / f / 1e5);
	}
	FILE *out = fopen((outDir + "/textures.tsv").c_str(), "w");
	if(out)
	{
		fprintf(out, "index\tbase\tw\th\tframes\tstored\tadditive\tmasked\tr\tg\tb\tname\n");
		for(size_t i = 0; i < tables.textures.size(); ++i)
		{
			const BlitRef::Texture &t = tables.textures[i];
			fprintf(out, "%zu\t%u\t%u\t%u\t%u\t%d\t%d\t%d\t%u\t%u\t%u\t%s\n", i, t.base, t.w, t.h, t.frames,
				t.art ? 2 : !t.data.empty(), t.additive, t.masked, t.r, t.g, t.b, t.name.c_str());
			if(!t.data.empty())
				if(FILE *a = fopen((outDir + "/texture_" + to_string(i) + (t.art ? ".art" : ".a8")).c_str(), "wb"))
				{
					if(t.art)
					{
						fwrite(t.palette.data(), 4, 256, a);
						fwrite(t.paint.data(), 1, 32, a);
					}
					fwrite(t.data.data(), 1, t.data.size(), a);
					fclose(a);
				}
		}
		fclose(out);
	}
	out = fopen((outDir + "/swizzles.tsv").c_str(), "w");
	if(out)
	{
		for(const BlitRef::Swizzle &s : tables.swizzles)
		{
			fprintf(out, "%d", s.override);
			for(int16_t v : s.m)
				fprintf(out, "\t%d", v);
			fprintf(out, "\n");
		}
		fclose(out);
	}
	if(tables.stars)
		if(FILE *s = fopen((outDir + "/stars.bin").c_str(), "wb"))
		{
			fwrite(tables.stars, 4, tables.starCount, s);
			fclose(s);
		}
}



void PortRender::SpriteItem(const Sprite *sprite, float frame, const float position[2], const float transform[4],
	float clip, float alpha, const Swizzle *swizzle)
{
	if(!record || !sprite || clip <= 0.f)
		return;
	if(target)
	{
		Keep(KEEP_SPRITE, sprite, frame, clip, alpha, nullptr, {position[0], position[1], transform[0], transform[1], transform[2], transform[3]}, swizzle);
		return;
	}
	uint32_t tex = SpriteTexture(sprite);
	const BlitRef::Texture &t = tables.textures[tex];
	// Vertex v in [-.5, .5]^2 maps to position + T v; texture (v.x + .5, (v.y + .5) clip).
	double ax = position[0] - .5 * transform[0] - .5 * transform[2];
	double ay = position[1] - .5 * transform[1] - .5 * transform[3];
	EmitSprite(BlitRef::M_PAL8, tex, FrameIndex(frame, t), SwizzleWord(swizzle),
		ax, ay, transform[0], transform[1], transform[2] / clip, transform[3] / clip,
		0., 1., 0., clip, t.w, t.h, alpha);
}



void PortRender::Batch(const Sprite *sprite, const vector<PortQuad> &data)
{
	if(!record || !sprite)
		return;
	uint32_t tex = SpriteTexture(sprite);
	const BlitRef::Texture &t = tables.textures[tex];
	for(const PortQuad &q : data)
	{
		const float *tl = &q.left, *tr = &q.rightX, *bl = &q.bottomX;
		double clip = 1. - q.edge;
		if(clip <= 0.)
			continue;
		double e1x = tr[0] - tl[0], e1y = tr[1] - tl[1];
		double e2x = (tl[0] - bl[0]) / clip, e2y = (tl[1] - bl[1]) / clip;
		EmitSprite(BlitRef::M_PAL8, tex, FrameIndex(q.frame, t), 0,
			tl[0] - e2x, tl[1] - e2y, e1x, e1y, e2x, e2y, 0., 1., 1. - clip, 1., t.w, t.h, q.alpha);
	}
}



void PortRender::Fill(const Point &center, const Point &size, const Color &color)
{
	if(!record)
		return;
	if(target)
	{
		Keep(KEEP_FILL, nullptr, 0.f, 0.f, 0.f, color.Get(), {F(center.X()), F(center.Y()), F(size.X()), F(size.Y())});
		return;
	}
	uint32_t c = ColorWord(color);
	if(!c)
		return;
	double left = CX + K * (center.X() - .5 * size.X()), right = CX + K * (center.X() + .5 * size.X());
	double top = CY + K * (center.Y() - .5 * size.Y()), bottom = CY + K * (center.Y() + .5 * size.Y());
	int x0 = max(clipX0, CeilInt(left - .5)), x1 = min(clipX1, CeilInt(right - .5));
	int y0 = max(clipY0, CeilInt(top - .5)), y1 = min(clipY1, CeilInt(bottom - .5));
	if(x0 >= x1 || y0 >= y1)
	{
		++culled;
		return;
	}
	{
		uint32_t *w = Alloc(4);
		w[0] = Header(BlitRef::OP_FILL, 0, 4);
#ifdef ES_HW
		w[1] = c;
		w[2] = Pack(x0, y0);
		w[3] = Pack(x1, y1);
		hiding |= PortCut::Hides(c, x1 - x0, y1 - y0);
#else
		w[1] = Pack(x0, y0);
		w[2] = Pack(x1, y1);
		w[3] = c;
#endif
	}
}



void PortRender::Line(const Point &from, const Point &to, float width, const Color &fromColor,
	const Color &toColor, bool roundCap)
{
	if(!record)
		return;
	if(target)
	{
		const float *c = fromColor.Get(), *d = toColor.Get();
		Keep(KEEP_LINE, nullptr, width, roundCap, 0.f, c, {F(from.X()), F(from.Y()), F(to.X()), F(to.Y()), d[0], d[1], d[2], d[3]});
		return;
	}
	if(Beside(min(from.X(), to.X()) - width - 1., max(from.X(), to.X()) + width + 1.,
			min(from.Y(), to.Y()) - width - 1., max(from.Y(), to.Y()) + width + 1., 3.))
	{
		++culled;
		return;
	}
	// Gradients are not a blitter primitive: the mean colour.
	const float *a = fromColor.Get(), *b = toColor.Get();
	float mean[4] = {(a[0] + b[0]) * .5f, (a[1] + b[1]) * .5f, (a[2] + b[2]) * .5f, (a[3] + b[3]) * .5f};
	uint32_t c = ColorWord(mean);
	if(!c)
		return;
	double dx = to.X() - from.X(), dy = to.Y() - from.Y();
	double length = sqrt(dx * dx + dy * dy);
	if(roundCap)
	{
		// ES: coverage = width - distance to the segment; the edge is where it is 0.5.
		double half = max(.5, width - .5);
		if(length > 0.)
		{
			double ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
			EmitSprite(BlitRef::M_SOLID, 0, 0, c, from.X() - nx * half, from.Y() - ny * half, dx, dy,
				2. * half * nx, 2. * half * ny, 0., 1., 0., 1., 1., 1., 1.);
			EmitHalfDisc(from.X(), from.Y(), half, -ux, -uy, c);
			EmitHalfDisc(to.X(), to.Y(), half, ux, uy, c);
		}
		else
			EmitRing(from.X(), from.Y(), half, 0., c, true, 0., 0., 0.);
	}
	else if(length > 0.)
	{
		// ES: a box of the given width, edge where its distance is 0.5.
		double half = .5 * width + .5;
		double ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
		EmitSprite(BlitRef::M_SOLID, 0, 0, c, from.X() - .5 * ux - nx * half, from.Y() - .5 * uy - ny * half,
			dx + ux, dy + uy, 2. * half * nx, 2. * half * ny, 0., 1., 0., 1., 1., 1., 1.);
	}
}



void PortRender::Ring(const Point &pos, float radius, float width, float fraction, const Color &color,
	float dash, float startAngle)
{
	if(!record)
		return;
	if(target)
	{
		Keep(KEEP_RING, nullptr, radius, width, fraction, color.Get(), {F(pos.X()), F(pos.Y()), dash, startAngle});
		return;
	}
	if(const double r = radius + width; Beside(pos.X() - r, pos.X() + r, pos.Y() - r, pos.Y() + r, 3.))
	{
		++culled;
		return;
	}
	uint32_t c = ColorWord(color);
	if(!c)
		return;
	// ES: coverage = width - |distance - radius|; the edge is where it is 0.5.
	double rout = radius + width - .5, rin = radius - width + .5;
	double start = startAngle * PI_D / 180.;
	double sweep = min(1.f, fraction) * 2. * PI_D;
	if(dash)
	{
		double period = 2. * PI_D / dash;
		double gap = radius > 0.f ? .5 / radius : 0.;
		for(double a0 = 0.; a0 < sweep; a0 += period)
			EmitRing(pos.X(), pos.Y(), rout, rin, c, false, start, a0 + gap, min(sweep, a0 + period - gap));
	}
	else
		EmitRing(pos.X(), pos.Y(), rout, rin, c, fraction >= 1.f, start, 0., sweep);
}



void PortRender::Pointer(const Point &center, const Point &angle, float width, float height, float offset,
	const Color &color)
{
	if(!record)
		return;
	if(target)
	{
		Keep(KEEP_POINTER, nullptr, width, height, offset, color.Get(), {F(center.X()), F(center.Y()), F(angle.X()), F(angle.Y())});
		return;
	}
	uint32_t c = ColorWord(color);
	if(!c)
		return;
	Point tip = center + angle * offset;
	Point base = center + angle * (offset - height);
	Point wing = Point(angle.Y(), -angle.X()) * (.5 * width);
	Point b1 = base + wing - tip, b2 = base - wing - tip;
	EmitSprite(BlitRef::M_TRI, 0, 0, c, tip.X(), tip.Y(), b1.X(), b1.Y(), b2.X(), b2.Y(),
		0., 1., 0., 1., 1., 1., 1.);
}



void PortRender::Outline(const Sprite *sprite, const Point &pos, const Point &size, const Color &color,
	const Point &unit, float frame)
{
	if(!record || !sprite)
		return;
	if(target)
	{
		Keep(KEEP_OUTLINE, sprite, frame, 0.f, 0.f, color.Get(), {F(pos.X()), F(pos.Y()), F(size.X()), F(size.Y()), F(unit.X()), F(unit.Y())});
		return;
	}
	uint32_t c = ColorWord(color);
	if(!c)
		return;
	uint32_t tex = SpriteTexture(sprite);
	const BlitRef::Texture &t = tables.textures[tex];
	Point uw = unit * size.X(), uh = unit * size.Y();
	double t0 = -uw.Y(), t1 = uw.X(), t2 = -uh.X(), t3 = -uh.Y();
	EmitSprite(BlitRef::M_OUTLINE, tex, FrameIndex(frame, t), c,
		pos.X() - .5 * t0 - .5 * t2, pos.Y() - .5 * t1 - .5 * t3, t0, t1, t2, t3, 0., 1., 0., 1., t.w, t.h, 1.);
}



void PortRender::PrepareFont(const Font *font)
{
	if(!record)
		return;
	for([[maybe_unused]] uint32_t texture : FontLetters(font).texture)
	{
#ifdef ES_HW
		HwFind(texture, true);
#endif
	}
}



void PortRender::Glyph(const Font *font, int glyph, float x, float y, float aspect, const Color &color)
{
	if(!record || !font)
		return;
	if(target)
	{
		// Most of what a target holds: long texts. Letters outside of it are not kept.
		if(y < -targetHeight * .5f - 40.f || y > targetHeight * .5f)
			return;
		Kept k;
		k.kind = KEEP_GLYPH;
		k.glyph = static_cast<uint16_t>(glyph);
		k.what = font;
		k.a = x;
		k.b = y;
		k.c = aspect;
		copy(color.Get(), color.Get() + 4, k.colour);
		target->ops.push_back(k);
		return;
	}
	uint32_t c = ColorWord(color);
	if(!c)
		return;
	const Letters &l = FontLetters(font);
	if(aspect == 1.f)
	{
		// The place in quarters of a pixel across and in eighths down.
		const double line = CY + K * y + l.line;
		const int qx = FloorInt((CX + K * x) * QUARTERS + .5);
		const int qy = textMoves ? FloorInt(line * EIGHTHS + .5) : FloorInt(line + .5) * EIGHTHS;
		const int x0 = qx >> 2, y0 = (qy >> 3) - l.above, cw = l.wide[glyph];
		const uint32_t tex = l.texture[qy & 7];
		const BlitRef::Texture &t = tables.textures[tex];
		const int from = (qx & 3) * l.strip + l.at[glyph];
		if(x0 >= clipX1 || y0 >= clipY1 || x0 + cw <= clipX0 || y0 + t.h <= clipY0)
		{
			++culled;
			return;
		}
		uint32_t *w = Alloc(5);
#ifdef ES_HW
		// The part of the cell that is on the screen.
		int left = max(0, clipX0 - x0), top = max(0, clipY0 - y0), right = min(cw, clipX1 - x0), bottom = min<int>(t.h, clipY1 - y0);
		w[0] = HwHeader(6, 5);
		w[1] = HwFind(tex, true).where;
		w[2] = c;
		w[3] = Pack(from + left, top);
		w[4] = static_cast<uint32_t>((x0 + left) | (y0 + top) << 10 | (right - left - 1) << 20) | static_cast<uint32_t>(bottom - top - 1) << 26;
		RunColour(w + 2);
		return;
#endif
		const bool cut = x0 < clipX0 || y0 < clipY0 || x0 + cw > clipX1 || y0 + t.h > clipY1;
		if(cut && clipped)
		{
			// The box to cut the letter at follows (only for the reference blitter).
			Alloc(2);
			w = buffer.data() + used - 7;
			w[5] = Pack(clipX0, clipY0);
			w[6] = Pack(clipX1, clipY1);
		}
		w[0] = Header(BlitRef::OP_TEXT, 0, cut && clipped ? 7 : 5);
		w[1] = tex;
		w[2] = Pack(from, cw);
		w[3] = Pack(x0, y0);
		w[4] = c;
		RunColour(w + 4);
		return;
	}
	// Stretched glyphs (underlines): the quad (x, y) + (aspect * glyphWidth, glyphHeight) * corner.
	const uint32_t tex = l.texture[0];
	const BlitRef::Texture &t = tables.textures[tex];
	const double all = t.w, wide = aspect / K, from = l.at[glyph];
	size_t before = used;
	EmitSprite(BlitRef::M_A8, tex, 0, c, x - from * wide, y + (l.line - l.above) / K, all * wide, 0., 0., t.h / K,
		from / all, (from + l.wide[glyph]) / all, 0., 1., t.w, t.h, 1.);
	// The colour is the sprite command's word 3 (when it was not culled).
#ifdef ES_HW
	if(used == before + 16)
#else
	if(used == before + 17)
#endif
		RunColour(buffer.data() + before + 3);
}



namespace {
	// The cache lookup of TextBegin and BlockBegin.
	bool RunBegin(const void *font, uint64_t extra, const string &text, double x, double y, bool underlines,
		const Color &color, uint64_t &hits, uint64_t &misses)
	{
		// With a colour of 0 every glyph is skipped.
		uint32_t c = ColorWord(color);
		if(!c)
			return true;
		const uint64_t what = Hash(text) ^ reinterpret_cast<uintptr_t>(font) * 0x165667B19E3779F9ull ^ underlines ^ extra * 0x27D4EB2F165667C5ull;
		const uint64_t key = what ^ Bits(x) * 0x9E3779B97F4A7C15ull ^ Bits(y) * 0xC2B2AE3D27D4EB4Full;
		textMoves = TextMoves(static_cast<uint32_t>(what ^ what >> 32), static_cast<uint32_t>(key ^ key >> 32));
		TextRun &run = textRuns[(key ^ key >> 29) % TEXT_RUNS];
		inHand = &run;
		if(run.valid && run.font == font && run.extra == extra && run.x == x && run.y == y
			&& run.underlines == underlines && run.moves == textMoves && run.text == text)
		{
			++hits;
			size_t n = run.words.size();
			uint32_t *w = Alloc(n);
			if(n)
				memcpy(w, run.words.data(), n * sizeof(uint32_t));
			for(uint16_t offset : run.colours)
				w[offset] = c;
			culled += run.culled;
			return true;
		}
		++misses;
		run.valid = false;
		run.font = font;
		run.extra = extra;
		run.x = x;
		run.y = y;
		run.underlines = underlines;
		run.moves = textMoves;
		run.text = text;
		run.colours.clear();
		recordingRun = &run;
		runStart = used;
		runCulled = culled;
		return false;
	}
}



bool PortRender::BlockBegin(const void *tag, uint64_t extra, const string &text, double x, double y,
	const Color &color)
{
	if(!record || !textCache || !textBlocks || recordingRun || target)
		return false;
	if(RunBegin(tag, extra, text, x, y, false, color, blockHits, blockMisses))
		return true;
	blockActive = (recordingRun != nullptr);
	return false;
}



void PortRender::BlockEnd()
{
	if(!blockActive)
		return;
	blockActive = false;
	TextEnd();
}



bool PortRender::ReuseBegin(int slot, int every)
{
	if(!record)
		return false;
	// Not recorded when every frame draws it.
	if(recordingRun || every <= 1 || target)
		return false;
	TextRun &run = reuseSlots[slot];
	inHand = &run;
	if(every > 1 && frames % every && run.valid)
	{
		++reuseHits;
		size_t n = run.words.size();
		uint32_t *w = Alloc(n);
		if(n)
			memcpy(w, run.words.data(), n * sizeof(uint32_t));
		culled += run.culled;
		return true;
	}
	run.valid = false;
	run.colours.clear();
	recordingRun = &run;
	runStart = used;
	runCulled = culled;
	reuseActive = true;
	return false;
}



void PortRender::ReuseEnd()
{
	if(!reuseActive)
		return;
	reuseActive = false;
	TextEnd();
}



bool PortRender::SameBegin(initializer_list<double> view)
{
	if(!record || !textCache || recordingRun || target)
		return false;
	if(sameSmooth != smooth || !equal(view.begin(), view.end(), sameView))
	{
		copy(view.begin(), view.end(), sameView);
		sameSmooth = smooth;
		sameFor = 0;
		sameRun.valid = false;
		return false;
	}
	// Texts that have moved come to rest first.
	if(sameFor <= static_cast<int>(STEADY) + 1)
	{
		++sameFor;
		return false;
	}
	inHand = &sameRun;
	if(sameRun.valid)
	{
		const size_t n = sameRun.words.size();
		uint32_t *w = Alloc(n);
		copy(sameRun.words.begin(), sameRun.words.end(), w);
		culled += sameRun.culled;
		smoothPixels += samePixels;
		return true;
	}
	sameRun.colours.clear();
	recordingRun = &sameRun;
	runStart = used;
	runCulled = culled;
	samePixels = smoothPixels;
	textMoves = false;
	sameActive = true;
	return false;
}



void PortRender::SameEnd()
{
	if(!sameActive)
		return;
	sameActive = false;
	TextEnd();
	samePixels = smoothPixels - samePixels;
}



bool PortRender::TextBegin(const Font *font, const string &text, double x, double y, bool underlines,
	const Color &color)
{
	if(!record || !textCache || target)
		return false;
	// Far beside the picture. Not at its very edge: a text that comes in must have been seen before, or it would not count as moving.
	// No letter is wider than 24 or higher than 40.
	if(Beside(x - 1., x - 1. + 24. * text.size(), y, y + 40., 40.))
		return true;
	if(recordingRun)
	{
		// Inside a block: drawn glyph by glyph, into the block's record.
		++nestedRuns;
		return false;
	}
	return RunBegin(font, 0, text, x, y, underlines, color, textHits, textMisses);
}



void PortRender::TextEnd()
{
	if(nestedRuns)
	{
		--nestedRuns;
		return;
	}
	if(!recordingRun)
		return;
	TextRun &run = *recordingRun;
	inHand = &run;
	recordingRun = nullptr;
	if(used - runStart > 65535)
		return;
	run.words.assign(buffer.data() + runStart, buffer.data() + used);
	run.culled = culled - runCulled;
	run.valid = true;
}



void PortRender::DropTexts()
{
	auto drop = [](TextRun &run) {
		if(&run == inHand || &run == recordingRun)
			return;
		run.valid = false;
		vector<uint32_t>().swap(run.words);
		vector<uint16_t>().swap(run.colours);
	};
	for(TextRun &run : textRuns)
		drop(run);
	for(TextRun &run : reuseSlots)
		drop(run);
	drop(sameRun);
}



void PortRender::StarParams(float zoom, float brightness, float elongation)
{
	if(!record)
		return;
#ifdef ES_HW
	hwStarLoaded = false;
	uint32_t *radius = hwStar, *inverse = hwStar + 16, *alpha = hwStar + 32;
#else
	uint32_t *w = Alloc(49);
	w[0] = Header(BlitRef::OP_STARPARAM, 0, 49);
	uint32_t *radius = w + 1, *inverse = w + 17, *alpha = w + 33;
#endif
	for(int i = 0; i < 16; ++i)
	{
		// starfield.vert: the size is (i + 20) / 16 world units, scaled by zoom^0.25.
		double size = (i + 20) / 16.;
		double r = size * pow(zoom, .25) * K;
		radius[i] = Fix(r);
		inverse[i] = static_cast<uint32_t>(min<uint64_t>(0xFFFFFFFFu, (1ull << 32) / max<uint32_t>(1, radius[i])));
		double a = brightness * (4. / (4. + elongation)) * size * .2 + .05;
		alpha[i] = static_cast<uint32_t>(lround(max(0., min(1., a)) * 255.));
	}
}



void PortRender::Stars(const vector<uint32_t> &stars, int first, int count, float offsetX, float offsetY, float zoom)
{
	if(!record || count <= 0)
		return;
	tables.stars = stars.data();
	tables.starCount = stars.size();
#ifdef ES_HW
	if(!hwStarLoaded)
	{
		uint32_t *w = Alloc(49);
		w[0] = HwHeader(4, 49);
		copy(hwStar, hwStar + 48, w + 1);
		hwStarLoaded = true;
	}
#endif
	{
		uint32_t *w = Alloc(6);
		w[0] = Header(BlitRef::OP_STARS, 0, 6);
#ifdef ES_HW
		w[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(stars.data() + first) / 4);
#else
		w[1] = static_cast<uint32_t>(first);
#endif
		w[2] = static_cast<uint32_t>(count);
		w[3] = Fix(CX + K * zoom * offsetX);
		w[4] = Fix(CY + K * zoom * offsetY);
		w[5] = Fix(K * zoom);
	}
}



void PortRender::TargetBegin(const void *id, const Point &size)
{
	if(!record)
		return;
	target = &targets[id];
	target->ops.clear();
	target->extra.clear();
	target->swizzles.clear();
	targetHeight = F(size.Y());
}



void PortRender::TargetEnd(const void *id)
{
	auto it = targets.find(id);
	if(it != targets.end() && target == &it->second)
		target = nullptr;
}



void PortRender::TargetGone(const void *id)
{
	TargetEnd(id);
	targets.erase(id);
}



void PortRender::TargetDraw(const void *id, const Point &shift, const Point &center, const Point &size, const float *fade)
{
	auto it = targets.find(id);
	if(!record || target || it == targets.end())
		return;
	Target &t = it->second;
	if(t.frame != frames)
	{
		if(t.frame + 1 == frames && (t.x != shift.X() || t.y != shift.Y()))
			t.steady = STEADY;
		else if(t.steady)
			--t.steady;
		t.x = shift.X();
		t.y = shift.Y();
		t.frame = frames;
	}
	textMoves = t.steady;
	const double left = center.X() - .5 * size.X(), top = center.Y() - .5 * size.Y();
	const double right = left + size.X(), bottom = top + size.Y();
	clipX0 = max(0, CeilInt(CX + K * left - .5));
	clipY0 = max(0, CeilInt(CY + K * top - .5));
	clipX1 = min(800, CeilInt(CX + K * right - .5));
	clipY1 = min(600, CeilInt(CY + K * bottom - .5));
	clipped = true;
	lastRing[2] = -1.;
	const float dx = F(shift.X()), dy = F(shift.Y());
	auto weight = [&](float x, float y) -> float {
		float w = 1.f;
		if(fade[0] > 0.f)
			w = min(w, (y - F(top)) / fade[0]);
		if(fade[1] > 0.f)
			w = min(w, (F(bottom) - y) / fade[1]);
		if(fade[2] > 0.f)
			w = min(w, (x - F(left)) / fade[2]);
		if(fade[3] > 0.f)
			w = min(w, (F(right) - x) / fade[3]);
		return max(0.f, w);
	};
	if(clipX0 < clipX1 && clipY0 < clipY1)
		for(const Kept &k : t.ops)
		{
			const float *e = t.extra.data() + k.extra;
			if(k.kind == KEEP_GLYPH)
			{
				const Font *font = static_cast<const Font *>(k.what);
				const float x = k.a + dx, y = k.b + dy, height = F(font->PortGlyphHeight());
				if(y > F(bottom) || y + height < F(top))
					continue;
				const float w = weight(x + F(font->PortGlyphWidth()) * .5f, y + height * .5f);
				Glyph(font, k.glyph, x, y, k.c, Color(k.colour[0] * w, k.colour[1] * w, k.colour[2] * w, k.colour[3] * w));
				continue;
			}
			const float x = e[0] + dx, y = e[1] + dy, w = weight(x, y);
			const Color color(k.colour[0] * w, k.colour[1] * w, k.colour[2] * w, k.colour[3] * w);
			if(k.kind == KEEP_SPRITE)
			{
				const float position[2] = {x, y};
				SpriteItem(static_cast<const Sprite *>(k.what), k.a, position, e + 2, k.b, k.c * w, t.swizzles[k.glyph]);
			}
			else if(k.kind == KEEP_FILL)
				Fill(Point(x, y), Point(e[2], e[3]), Color(k.colour[0], k.colour[1], k.colour[2], k.colour[3]));
			else if(k.kind == KEEP_LINE)
				Line(Point(x, y), Point(e[2] + dx, e[3] + dy), k.a, color, Color(e[4] * w, e[5] * w, e[6] * w, e[7] * w), k.b != 0.f);
			else if(k.kind == KEEP_RING)
				Ring(Point(x, y), k.a, k.b, k.c, color, e[2], e[3]);
			else if(k.kind == KEEP_POINTER)
				Pointer(Point(x, y), Point(e[2], e[3]), k.a, k.b, k.c, color);
			else if(k.kind == KEEP_OUTLINE)
				Outline(static_cast<const Sprite *>(k.what), Point(x, y), Point(e[2], e[3]), color, Point(e[4], e[5]), k.a);
		}
	clipX0 = clipY0 = 0;
	clipX1 = 800;
	clipY1 = 600;
	clipped = false;
	lastRing[2] = -1.;
}



void PortRender::Fog(const unsigned char *mask, int columns, int rows, double left, double top, double width, double height, bool changed)
{
	if(!record)
		return;
	if(!fogReady)
	{
		fogReady = true;
		changed = true;
		for(int i = 0; i < 2; ++i)
		{
			BlitRef::Texture t;
			t.name = "fog/" + to_string(i);
			t.w = FOG_W;
			t.h = FOG_H;
#ifndef ES_HW
			t.data.assign(static_cast<size_t>(FOG_W) * FOG_H, 0);
#endif
			fogTexture[i] = AddTexture(std::move(t));
		}
	}
	if(changed && mask)
	{
		fogNow ^= 1;
#ifdef ES_HW
		uint8_t *const out = fogTiles[fogNow];
#else
		uint8_t *const out = tables.textures[fogTexture[fogNow]].data.data();
#endif
		// Point (i, j) of the fog lies at ((i + .5) * 4, (j + .5) * 4) on the 800 x 600 screen; the mask's points are the middles
		// of its cells, as OpenGL has it. In 1/256 of a cell; between the middles the fog changes evenly.
		const double stepX = 4. / K / width * columns * 256., stepY = 4. / K / height * rows * 256.;
		const double firstX = (2. - CX) / K - left, firstY = (2. - CY) / K - top;
		const int startX = RoundInt((firstX / width * columns - .5) * 256.), startY = RoundInt((firstY / height * rows - .5) * 256.);
		const int addX = RoundInt(stepX * 256.), addY = RoundInt(stepY * 256.);
		for(int j = 0; j < FOG_H; ++j)
		{
			const int v = clamp(startY + (j * addY >> 8), 0, (rows - 1) * 256 - 1), row = v >> 8, fy = v & 255;
			const unsigned char *const a = mask + row * columns, *const b = a + columns;
			for(int i = 0; i < FOG_W; ++i)
			{
				const int u = clamp(startX + (i * addX >> 8), 0, (columns - 1) * 256 - 1), at = u >> 8, fx = u & 255;
				const int up = a[at] * (256 - fx) + a[at + 1] * fx, down = b[at] * (256 - fx) + b[at + 1] * fx;
				const uint8_t value = static_cast<uint8_t>((up * (256 - fy) + down * fy) >> 16);
#ifdef ES_HW
				out[((j >> 2) * (FOG_W / 8) + (i >> 3)) * 32 + (j & 3) * 8 + (i & 7)] = value;
#else
				out[j * FOG_W + i] = value;
#endif
			}
		}
	}
	EmitSprite(BlitRef::M_A8, fogTexture[fogNow], 0, 0xFF000000u, -CX / K, -CY / K, 800. / K, 0., 0., 600. / K, 0., 1., 0., 1., FOG_W, FOG_H, 1.);
}



void PortRender::Cursor(int x, int y)
{
	if(!record)
		return;
	const double left = x - 512., top = y - 384.;
	// A white arrow with a dark edge: two triangles, each from its tip.
	EmitSprite(BlitRef::M_TRI, 0, 0, 0xFF000000u, left - 1.5, top - 3.5, 0., 25., 18., 18., 0., 1., 0., 1., 1., 1., 1.);
	EmitSprite(BlitRef::M_TRI, 0, 0, 0xFFF0F0F0u, left, top, 0., 18.5, 13., 13., 0., 1., 0., 1., 1., 1., 1.);
}
