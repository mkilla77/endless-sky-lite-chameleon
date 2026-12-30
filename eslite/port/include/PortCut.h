// ES-lite port, Stage 3d: the same picture with less work for the blitter (gfx/rtl/blitter.sv, format of the lists there).
// The emulator checks both with every picture of a run (board/emu, --cut). CC0.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace PortCut {
	struct Box {
		int x0, y0, x1, y1;
		bool Empty() const { return x0 >= x1 || y0 >= y1; }
	};

	// The part of a ring's box that a segment of at most half a turn can reach. The blitter draws a pixel at the place p (from the centre)
	// if cross(d0, p) <= 0 and cross(d1, p) > 0 and ri <= |p| < ro. ro, ri, px, py: 1/16 pixels; px, py: the box's first pixel, from the centre;
	// dx, dy: the two ends as directions in 1/16384; w, h: the size of the box. The result is in pixels from the box's corner.
	inline Box Segment(int ro, int ri, int dx0, int dy0, int dx1, int dy1, int px, int py, int w, int h)
	{
		const int ax = ro * dx0 >> 14, ay = ro * dy0 >> 14, bx = ro * dx1 >> 14, by = ro * dy1 >> 14;
		const int cx = ri * dx0 >> 14, cy = ri * dy0 >> 14, ex = ri * dx1 >> 14, ey = ri * dy1 >> 14;
		int left = std::min(std::min(ax, bx), std::min(cx, ex)), right = std::max(std::max(ax, bx), std::max(cx, ex));
		int top = std::min(std::min(ay, by), std::min(cy, ey)), bottom = std::max(std::max(ay, by), std::max(cy, ey));
		// Where the segment crosses an axis, it reaches farther than its corners.
		if(dy0 >= 0 && dy1 <= 0)
			right = ro;
		if(dy0 <= 0 && dy1 >= 0)
			left = -ro;
		if(dx0 <= 0 && dx1 >= 0)
			bottom = ro;
		if(dx0 >= 0 && dx1 <= 0)
			top = -ro;
		return {std::max(0, ((left - px) >> 4) - 1), std::max(0, ((top - py) >> 4) - 1),
			std::min(w, ((right - px) >> 4) + 3), std::min(h, ((bottom - py) >> 4) + 3)};
	}

	// A fill that hides all that is below it, and is large enough to be worth a look at the whole list.
	inline bool Hides(uint32_t colour, int width, int height) { return colour >> 24 == 255 && width * height >= 60000; }

	// Leaves out what such fills paint over later: whole commands, or the covered side of a box. Gives the new length of the list.
	inline size_t Hidden(uint32_t *list, size_t words)
	{
		constexpr int MOST = 4;
		struct { size_t at; Box box; } fills[MOST];
		int count = 0;
		for(size_t i = 0; i < words; i += list[i] >> 16)
			if((list[i] & 255) == 1 && Hides(list[i + 1], (list[i + 3] & 0xFFFF) - (list[i + 2] & 0xFFFF), (list[i + 3] >> 16) - (list[i + 2] >> 16)))
			{
				if(count == MOST)
				{
					for(int k = 1; k < MOST; ++k)
						fills[k - 1] = fills[k];
					--count;
				}
				fills[count++] = {i, {static_cast<int>(list[i + 2] & 0xFFFF), static_cast<int>(list[i + 2] >> 16),
					static_cast<int>(list[i + 3] & 0xFFFF), static_cast<int>(list[i + 3] >> 16)}};
			}
		if(!count)
			return words;
		size_t to = 0;
		for(size_t i = 0; i < words; )
		{
			uint32_t *const c = list + i;
			const uint32_t op = c[0] & 255, length = c[0] >> 16;
			// Where the box is: two words for its corners, or one for a piece of text.
			uint32_t *const at = op == 1 ? c + 2 : op == 2 ? c + (length == 16 ? 4 : 2) : nullptr;
			Box b = {0, 0, 0, 0};
			if(at)
				b = {static_cast<int>(at[0] & 0xFFFF), static_cast<int>(at[0] >> 16), static_cast<int>(at[1] & 0xFFFF), static_cast<int>(at[1] >> 16)};
			else if(op == 6)
			{
				b.x0 = c[4] & 1023;
				b.y0 = c[4] >> 10 & 1023;
				b.x1 = b.x0 + (c[4] >> 20 & 63) + 1;
				b.y1 = b.y0 + (c[4] >> 26) + 1;
			}
			const Box was = b;
			// A ring's box starts with values for its first pixel that a cut on the left or at the top would change.
			const bool linear = op == 1 || (op == 2 && (c[0] >> 8 & 7) <= 2);
			bool drop = false;
			if(at || op == 6)
				for(int k = 0; k < count && !drop; ++k)
				{
					const Box &f = fills[k].box;
					if(fills[k].at <= i)
						continue;
					const bool wide = f.x0 <= b.x0 && f.x1 >= b.x1, high = f.y0 <= b.y0 && f.y1 >= b.y1;
					if(wide && high)
						drop = true;
					else if(!at)
						continue;
					else if(high && f.x1 > b.x0 && f.x0 < b.x1)
					{
						if(f.x1 >= b.x1)
							b.x1 = f.x0;
						else if(f.x0 <= b.x0 && linear)
							b.x0 = f.x1;
					}
					else if(wide && f.y1 > b.y0 && f.y0 < b.y1)
					{
						if(f.y1 >= b.y1)
							b.y1 = f.y0;
						else if(f.y0 <= b.y0 && linear)
							b.y0 = f.y1;
					}
				}
			if(!drop)
			{
				if(at && (b.x0 != was.x0 || b.y0 != was.y0 || b.x1 != was.x1 || b.y1 != was.y1))
				{
					at[0] = b.x0 | b.y0 << 16;
					at[1] = b.x1 | b.y1 << 16;
					if(op == 2)
					{
						// The place in the picture of the new first pixel.
						const uint32_t dx = b.x0 - was.x0, dy = b.y0 - was.y0;
						at[2] += dx * at[4] + dy * at[6];
						at[3] += dx * at[5] + dy * at[7];
					}
				}
				if(to != i)
					std::copy(c, c + length, list + to);
				to += length;
			}
			i += length;
		}
		return to;
	}
}
