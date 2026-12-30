// ES-lite Stage 1b: software renderer. ES's shader classes call these hooks where
// they would draw with OpenGL; each call becomes blitter commands (BlitRef.h) for an
// 800x600 RGB555 screen. ES's logical screen is 1024x768 around (0, 0); it is
// scaled by 25/32. With --render DIR the reference blitter also runs each frame and
// writes frames (BMP), command lists and the texture table to DIR.
#pragma once
#include "PortQuad.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

class Color;
class Font;
class Point;
class Sprite;
class Swizzle;

namespace PortRender {
	// Build command lists while drawing (--record, or --render).
	extern bool record;
	// Rasterize every frame and write every Nth one here (--render DIR, --render-every N).
	extern std::string outDir;
	extern int writeEvery;
	// --render-commands DIR: write every frame's command list, without rasterizing it.
	extern bool commandsOnly;
	// --half-art: things in space are stored at half their image size, as the core will keep them
	// (the 800x600 screen shows them at 39 %).
	extern bool halfArt;
	// Build the sprite, batch and radar lists in this step's calculation. The main loop
	// clears it for steps whose lists will not be drawn; those lists then only advance
	// each sprite's animation, which can draw a random number on its first step.
	extern bool buildLists;
	// --all-lists: build them in every step, as ES does (for comparisons).
	extern bool allLists;
	// --no-text-cache: draw every string glyph by glyph (for comparisons).
	extern bool textCache;
	// --no-text-blocks: cache message strings word by word, not as one block.
	extern bool textBlocks;
	// --hide LIST: leave parts of the flight screen out, to measure what each costs
	// (bits: see HIDE_*). For measurements only; it changes the picture.
	extern unsigned hide;
	enum : unsigned {
		HIDE_RADAR = 1, HIDE_STATUS = 2, HIDE_MESSAGES = 4, HIDE_HUD = 8, HIDE_ESCORTS = 16,
		HIDE_MINIMAP = 32, HIDE_AMMO = 64, HIDE_LABELS = 128, HIDE_TARGETS = 256
	};

	// Keep the next picture as this BMP file (the reference blitter draws it; not with the core's lists).
	extern std::string shot;

	// A hash of the commands of the frame built last (needs --record).
	uint64_t FrameHash();
	void BeginFrame();
	// glClear: forget what was drawn since BeginFrame.
	void Clear();
	void EndFrame();
	// Leave out what a large panel hides (the core's lists only; --no-cut switches it off).
	extern bool cutHidden;
	// Microseconds that the processor has waited for the blitter and the screen (on the core).
	extern uint32_t waited;
	// Print the per-frame averages; write the tables when rendering.
	void Report();

	// Hooks, in ES's logical coordinates.
	void SpriteItem(const Sprite *sprite, float frame, const float position[2], const float transform[4],
		float clip, float alpha, const Swizzle *swizzle);
	void Batch(const Sprite *sprite, const std::vector<PortQuad> &data);
	void Fill(const Point &center, const Point &size, const Color &color);
	void Line(const Point &from, const Point &to, float width, const Color &fromColor, const Color &toColor,
		bool roundCap);
	void Ring(const Point &pos, float radius, float width, float fraction, const Color &color, float dash,
		float startAngle);
	void Pointer(const Point &center, const Point &angle, float width, float height, float offset,
		const Color &color);
	void Outline(const Sprite *sprite, const Point &pos, const Point &size, const Color &color,
		const Point &unit, float frame);
	void Glyph(const Font *font, int glyph, float x, float y, float aspect, const Color &color);
	// Give back the memory of all kept texts; they are made again when they are drawn.
	void DropTexts();
	// Makes the letters of a font ready (about a second of the core's time: done before the game memory is kept).
	void PrepareFont(const Font *font);
	// Around Font::DrawAliased: TextBegin returns true if it emitted the string's commands
	// from an earlier call with the same font, string, position and underline mode (or if
	// the colour makes them empty); otherwise the glyphs are drawn and TextEnd keeps them.
	bool TextBegin(const Font *font, const std::string &text, double x, double y, bool underlines,
		const Color &color);
	void TextEnd();
	// The same for a block of text drawn in one colour (a wrapped message): tag and extra
	// stand for everything besides text and position that shapes it (font, width). Text
	// drawn inside the block is recorded into it, not cached on its own.
	bool BlockBegin(const void *tag, uint64_t extra, const std::string &text, double x, double y,
		const Color &color);
	void BlockEnd();
	// --hud-every N, --radar-every N: draw the HUD panel or the radar in one frame of N and
	// repeat its commands in the others (a look change: they update at 30/N Hz).
	extern int hudEvery;
	extern int radarEvery;
	enum : int { REUSE_HUD = 0, REUSE_RADAR = 1 };
	// Around a part of the frame: returns true if it repeated the part's commands from an
	// earlier frame; otherwise the part is drawn and ReuseEnd keeps it.
	bool ReuseBegin(int slot, int every);
	void ReuseEnd();
	// Around the lines, rings and names of the star map, which are the same in every picture until somebody moves it. "view" is
	// everything they depend on. Returns true if it is as before and the commands could be repeated; otherwise draw, then SameEnd.
	bool SameBegin(std::initializer_list<double> view);
	void SameEnd();
	void StarParams(float zoom, float brightness, float elongation);
	void Stars(const std::vector<uint32_t> &stars, int first, int count, float offsetX, float offsetY, float zoom);

	// ES's RenderBuffer: what is drawn between TargetBegin and TargetEnd is kept as a list for this target (coordinates
	// around the target's middle) and drawn by TargetDraw, moved by shift and cut off at the edges of a box. ES fades it out
	// towards the edges over fade[] = top, bottom, left, right; here each letter gets the brightness of its middle.
	void TargetBegin(const void *target, const Point &size);
	void TargetEnd(const void *target);
	void TargetDraw(const void *target, const Point &shift, const Point &center, const Point &size, const float *fade);
	void TargetGone(const void *target);
	// The fog on the star map: black where the mask (0 to 255, columns x rows) says so, smoothed, over the box from left, top
	// with this width and height. The mask is only looked at if it changed.
	void Fog(const unsigned char *mask, int columns, int rows, double left, double top, double width, double height, bool changed);
	// The mouse pointer; the place is counted from the top left of ES's 1024 x 768 screen.
	void Cursor(int x, int y);
}
