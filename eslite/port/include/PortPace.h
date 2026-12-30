// ES-lite: how many logic steps the next picture stands for. A step is always 1/60 s of the game, so the steps have to keep up with the
// refreshes of the screen; pictures are left out instead. Before, a picture simply got as many steps as the last one took refreshes, so
// after one slow picture the next was slow as well, for ever. Now: the smallest number that the processor manages in its time, and what
// is missing then is made up later, but only by pictures that really gain a step: one more step that costs one more refresh gains nothing.
#pragma once
#include <algorithm>
#include <cstdint>

struct PortPace {
	static constexpr int REFRESH = 16579;	// microseconds
	static constexpr int SPARE = 600;		// left over in every picture
	static constexpr int MOST = 6;			// steps in a picture
	static constexpr int LATE = 4;			// so many steps behind: catch up now, at the cost of a few pictures
	static constexpr int PAUSE = 15;		// refreshes: this was no slow picture, something was loaded

	int owed = 0;				// steps behind the clock (less than zero: ahead)
	uint32_t lost = 0;			// steps that were given up: the game was slower than the clock
	uint32_t pauses = 0, paused = 0;	// how often something was loaded, and the refreshes for which the game stood still
	int step = 0, draw = 0;		// microseconds, smoothed
	int last = 0;
	bool catching = false;
	uint32_t count = 0;

	// n: the least number of steps; took: refreshes since the last call; stepTime: microseconds that all its steps took, drawTime: the drawing.
	int Next(int n, int took, int stepTime, int drawTime)
	{
		++count;
		if(last)
		{
			const int one = std::min(stepTime / last, 100000);
			step = step ? step + (one - step) / 4 : one;
			draw = draw ? draw + (std::min(drawTime, 100000) - draw) / 4 : drawTime;
			if(took > PAUSE)
			{
				owed = 0;
				++pauses;
				paused += took - last;
			}
			else
				owed += took - last;
			if(owed > 2 * LATE)
			{
				lost += owed - 2 * LATE;
				owed = 2 * LATE;
			}
		}
		int want = n;
		while(want < MOST && want * (REFRESH - step) < draw + SPARE)
			++want;
		catching = catching ? owed > 0 : owed >= LATE;
		if(owed < 0)
			want = std::max(n, want + owed);
		else if(catching)
		{
			// The shortest picture that takes one refresh less than it has steps. If there is none, the processor cannot do better.
			for(int more = n + 1; more <= MOST; ++more)
				if(more * step + draw + SPARE <= (more - 1) * REFRESH)
				{
					want = std::max(want, more);
					break;
				}
		}
		// There is time for one more: every third picture, so that nobody sees it.
		else if(owed && want < MOST && count % 3 == 0 && (want + 1) * step + draw + SPARE <= want * REFRESH)
			++want;
		last = want;
		return want;
	}
};
