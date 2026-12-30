// ES-lite port, Stage 3d (see PortCore.h).
#include "PortCore.h"

#include "PortConfig.h"

#include <cstdlib>

using namespace std;

#ifndef ES_HW
namespace PortCore {
	bool showSpeed = false;
	bool mayLeave = true;

	bool Present() { return false; }
	void Start() {}
	void Poll() {}
	void StepsDone() {}
	int StepsForPicture(int n) { return n; }
	void DrawSpeed() {}
	void Restart(const string &, const char *) { _Exit(5); }
	const char *ToCard(const string &) { return nullptr; }
	string Kept() { return {}; }
	void Leave() { _Exit(6); }
}
#else
#include "Color.h"
#include "Point.h"
#include "PortInput.h"
#include "PortPace.h"
#include "PortReload.h"
#include "PortRender.h"
#include "PortStick.h"
#include "PortStore.h"
#include "Screen.h"
#include "text/Font.h"
#include "text/FontSet.h"

#include "hwmap.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

extern "C" {
#include "fat.h"
#include "input.h"
#include "clock.h"
#include "save.h"
#include "snd.h"
	extern volatile uint32_t hwRun;
	extern uint32_t port_heap_end;
	void trapStart();
	void hwTrap();
}
const char *PortCardOpen(const char *path);
void hwStop(const char *what, uint32_t a, uint32_t b);

namespace {
	string kept;
	// Why the card cannot be used for saved games.
	const char *noFile = nullptr;

	// What is pressed at the moment, and what was: for the keys of the C64 and the joysticks.
	constexpr SDL_Keycode CTRL = SDL_SCANCODE_TO_KEYCODE(224), SHIFT = SDL_SCANCODE_TO_KEYCODE(225), ALT = SDL_SCANCODE_TO_KEYCODE(226);
	constexpr SDL_Keycode RIGHTCTRL = SDL_SCANCODE_TO_KEYCODE(228), RIGHTSHIFT = SDL_SCANCODE_TO_KEYCODE(229), RIGHTALT = SDL_SCANCODE_TO_KEYCODE(230);
	constexpr SDL_Keycode F(int n) { return SDL_SCANCODE_TO_KEYCODE(57 + n); }
	struct Keys {
		SDL_Keycode down[24] = {};
		int count = 0;
		void Add(SDL_Keycode key)
		{
			if(key && !Has(key) && count < 24)
				down[count++] = key;
		}
		bool Has(SDL_Keycode key) const { return find(down, down + count, key) != down + count; }
	};
	void Change(Keys &was, const Keys &is)
	{
		for(int i = 0; i < was.count; ++i)
			if(!is.Has(was.down[i]))
				PortInput::Key(was.down[i], false);
		for(int i = 0; i < is.count; ++i)
			if(!was.Has(is.down[i]))
				PortInput::Key(is.down[i], true);
		was = is;
	}

	// PS/2 set 2, US keyboard.
	SDL_Keycode Code(u code, bool extended)
	{
		static const SDL_Keycode PLAIN[0x84] = {
			0, F(9), 0, F(5), F(3), F(1), F(2), F(12), 0, F(10), F(8), F(6), F(4), SDLK_TAB, '`', 0,
			0, ALT, SHIFT, 0, CTRL, 'q', '1', 0, 0, 0, 'z', 's', 'a', 'w', '2', 0,
			0, 'c', 'x', 'd', 'e', '4', '3', 0, 0, ' ', 'v', 'f', 't', 'r', '5', 0,
			0, 'n', 'b', 'h', 'g', 'y', '6', 0, 0, 0, 'm', 'j', 'u', '7', '8', 0,
			0, ',', 'k', 'i', 'o', '0', '9', 0, 0, '.', '/', 'l', ';', 'p', '-', 0,
			0, 0, '\'', 0, '[', '=', 0, 0, SDLK_CAPSLOCK, RIGHTSHIFT, SDLK_RETURN, ']', 0, '\\', 0, 0,
			0, '\\', 0, 0, 0, 0, SDLK_BACKSPACE, 0, 0, SDLK_KP_1, 0, SDLK_KP_4, SDLK_KP_7, 0, 0, 0,
			SDLK_KP_0, SDLK_KP_PERIOD, SDLK_KP_2, SDLK_KP_5, SDLK_KP_6, SDLK_KP_8, SDLK_ESCAPE, 0,
			F(11), SDLK_KP_PLUS, SDLK_KP_3, SDLK_KP_MINUS, SDLK_KP_MULTIPLY, SDLK_KP_9, 0, 0, 0, 0, 0, F(7)};
		if(!extended)
			return code < 0x84 ? PLAIN[code] : 0;
		switch(code)
		{
			case 0x11: return RIGHTALT;
			case 0x14: return RIGHTCTRL;
			case 0x4A: return SDLK_KP_DIVIDE;
			case 0x5A: return SDLK_KP_ENTER;
			case 0x69: return SDLK_END;
			case 0x6B: return SDLK_LEFT;
			case 0x6C: return SDLK_HOME;
			case 0x70: return SDLK_INSERT;
			case 0x71: return SDLK_DELETE;
			case 0x72: return SDLK_DOWN;
			case 0x74: return SDLK_RIGHT;
			case 0x75: return SDLK_UP;
			case 0x7A: return SDLK_PAGEDOWN;
			case 0x7D: return SDLK_PAGEUP;
		}
		return 0;
	}

	// The C64's keyboard, eight keys for each row. CTRL lies where a PC has Tab (fire), the arrow left is Escape as in the C64's own programs.
	void C64Keys(Keys &keys)
	{
		static const SDL_Keycode KEYS[64] = {
			SDLK_BACKSPACE, SDLK_RETURN, SDLK_RIGHT, F(7), F(1), F(3), F(5), SDLK_DOWN,
			'3', 'w', 'a', '4', 'z', 's', 'e', SHIFT, '5', 'r', 'd', '6', 'c', 'f', 't', 'x',
			'7', 'y', 'g', '8', 'b', 'h', 'u', 'v', '9', 'i', 'j', '0', 'm', 'k', 'o', 'n',
			'=', 'p', 'l', '-', '.', ';', '\'', ',', '\\', SDLK_KP_MULTIPLY, ';', SDLK_HOME, RIGHTSHIFT, '=', '`', '/',
			'1', SDLK_ESCAPE, SDLK_TAB, '2', ' ', CTRL, 'q', SDLK_ESCAPE};
		static uint32_t before[2] = {~0u, ~0u};
		const uint32_t raw[2] = {IO(0x28), IO(0x2C)};
		// A key counts when two readings agree.
		const uint32_t both[2] = {~(raw[0] | before[0]), ~(raw[1] | before[1])};
		before[0] = raw[0];
		before[1] = raw[1];
		auto pressed = [&](int i) { const int bit = (i >> 3) + (i & 7) * 8; return both[bit >> 5] >> (bit & 31) & 1; };
		if(!(both[0] | both[1]))
			return;
		const bool shift = pressed(15) || pressed(52);
		bool changed = false;
		for(int i = 0; i < 64; ++i)
			if(pressed(i) && i != 15 && i != 52)
			{
				SDL_Keycode key = KEYS[i];
				if(shift && (i < 8 && i != 1))
				{
					changed = true;
					key = i == 0 ? static_cast<SDL_Keycode>(SDLK_DELETE) : i == 2 ? static_cast<SDL_Keycode>(SDLK_LEFT)
						: i == 7 ? static_cast<SDL_Keycode>(SDLK_UP) : key + 1;
				}
				keys.Add(key);
			}
		if(shift && !changed)
			keys.Add(SHIFT);
	}

	uint32_t refreshes = 0;
	PortPace pace;
	// Microseconds: when the steps of this picture began and ended, and all waiting before that.
	uint32_t stepsFrom = 0, stepsTo = 0, waitedBefore = 0;
	// For the display of the speed.
	uint32_t pictures = 0, since = 0, waited = 0, speed = 0, load = 0;
}



namespace PortCore {
	bool showSpeed = false;
	bool mayLeave = true;



	bool Present() { return hwRun == 2; }



	void Start()
	{
		trapStart();
		// What the game had to keep before it was loaded again.
		uint32_t *const box = reinterpret_cast<uint32_t *>(HW_BOX);
		if(box[0] == HW_KEEP && box[1] > 0x100000 && box[1] < HW_LOG && box[2] <= HW_LOG - box[1])
			kept.assign(reinterpret_cast<const char *>(box[1]), box[2]);
		const bool again = box[0] == HW_KEEP;
		box[0] = 0;
		// The reason for a second start lies behind the block's last line.
		if(size_t end = kept.rfind("\tend "); again)
		{
			end = end == string::npos ? 0 : kept.find('\n', end) + 1;
			printf("AGAIN: %s\n", end < kept.size() ? kept.c_str() + end : "another pilot, or back to the title");
			kept.resize(end);
		}
		const char *error = nullptr;
		if(u r = fatMount())
			error = fatText(r);
		if(!error)
			error = PortCardOpen("ESLITE/DATA.PAK");
		if(!error)
			error = PortStore::Open("ESLITE/ART.PAK", HW_LOG);
		if(error)
			hwStop(error, 0, 0);
		// Saved games: those in memory are the newest; after power-on, those on the card.
		// A card that does not answer just now gets some seconds: without them the game would start as if there were no pilots.
		for(u k = 0; k < 10; ++k)
		{
			sd.lastError = 0;
			if(k)
			{
				printf("SAVES: %s, once more\n", noFile);
				for(const u t = now(); now() - t < 500000; ) {}
				if(u r = fatMount())
				{
					noFile = fatText(r);
					continue;
				}
			}
			noFile = saveOpen();
			if(!noFile && saves.number && kept.empty())
			{
				// A word more: the card's reader writes whole words.
				kept.resize(saves.bytes + 4);
				char *to = reinterpret_cast<char *>((reinterpret_cast<uintptr_t>(kept.data()) + 3) & ~3u);
				noFile = saveRead(to);
				memmove(kept.data(), to, saves.bytes);
				kept.resize(noFile ? 0 : saves.bytes);
			}
			if(!noFile || !sd.lastError)
				break;
		}
		PortReload::trouble = noFile ? noFile : "";
		if(noFile)
			printf("SAVES: IN MEMORY ONLY: %s\n", noFile);
		else
			printf("SAVES: on the card, number %u, %u bytes\n", saves.number, saves.bytes);
		struct clock time;
		if(const char *why = clockRead(&time))
			printf("CLOCK: %s\n", why);
		else
			printf("CLOCK: %04u-%02u-%02u %02u:%02u:%02u\n", time.year, time.month, time.day, time.hour, time.minute, time.second);
		inputTrap = hwTrap;
		inputStart();
		PortStick::Settle();
		refreshes = IO(0x10);
		since = now();
		printf("CORE %08x started, card %u MB, mouse %d, %zu bytes kept\n", static_cast<unsigned>(IO(0x58)), sd.sectors >> 11, in.mouse, kept.size());
	}



	string Kept()
	{
		string s;
		s.swap(kept);
		return s;
	}



	void Poll()
	{
		PortStore::Poll();
		while(u code = inputCode())
			PortInput::Key(Code(code & 255, code & 512), !(code & 256));

		static Keys keysWere;
		Keys keys;
		C64Keys(keys);
		Change(keysWere, keys);
		PortStick::lines = inputSticks();

		static int x = -1, y = -1, wheel = 0, pointerX = 0, pointerY = 0;
		static u buttons = 0;
		if(in.mouse)
		{
			// The joystick has moved the pointer: the mouse goes on from there.
			if(x >= 0 && (PortInput::mouseX != pointerX || PortInput::mouseY != pointerY))
			{
				in.x = x = PortInput::mouseX * 800 / 1024;
				in.y = y = PortInput::mouseY * 600 / 768;
			}
			if(in.x != x || in.y != y)
			{
				if(x >= 0)
					PortInput::MouseTo((in.x * 1024 + 400) / 800, (in.y * 768 + 300) / 600);
				x = in.x;
				y = in.y;
			}
			static const int NUMBER[3] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE};
			for(int i = 0; i < 3; ++i)
				if((buttons ^ in.buttons) >> i & 1)
					PortInput::Button(NUMBER[i], in.buttons >> i & 1);
			buttons = in.buttons;
			if(in.wheel != wheel)
			{
				PortInput::Wheel(in.wheel - wheel);
				wheel = in.wheel;
			}
			pointerX = PortInput::mouseX;
			pointerY = PortInput::mouseY;
		}
	}



	void StepsDone()
	{
		if(Present())
			stepsTo = now();
	}



	int StepsForPicture(int n)
	{
		if(!Present())
			return n;
		const uint32_t r = IO(0x10), took = r - refreshes, at = now();
		refreshes = r;
		++pictures;
		const int steps = pace.Next(n, min<uint32_t>(took, 1000), stepsTo - stepsFrom, at - stepsTo - (PortRender::waited - waitedBefore));
		stepsFrom = stepsTo = at;
		waitedBefore = PortRender::waited;
		const uint32_t t = at - since;
		if(t >= 1000000)
		{
			speed = (pictures * 1000000ull + t / 2) / t;
			load = 100 - min<uint32_t>(100, (PortRender::waited - waited) * 100ull / t);
			waited = PortRender::waited;
			since += t;
			const uint32_t shown = pictures;
			pictures = 0;
			// The log also says how it goes, every ten seconds. All times are real ones: a "second" with a pause in it is longer.
			static uint32_t piece = 0, slowest = 99, all = 0;
			static uint64_t total = 0;
			slowest = min(slowest, speed);
			all += shown;
			piece += t;
			total += t;
			if(piece >= 10000000)
			{
				printf("TIME %u: %u pictures/s, slowest second %u, processor %u%%, step %d us, drawing %d us, %u steps lost, %u pauses of %u ms, heap up to %x, %u KB of pictures in memory, %u read, %u thrown out, %u ships (most %u), %u shots in %s\n",
					static_cast<unsigned>((total + 500000) / 1000000), static_cast<unsigned>((all * 1000000ull + piece / 2) / piece), static_cast<unsigned>(slowest), static_cast<unsigned>(load),
					pace.step, pace.draw, static_cast<unsigned>(pace.lost), static_cast<unsigned>(pace.pauses), static_cast<unsigned>(pace.paused * static_cast<uint64_t>(PortPace::REFRESH) / 1000),
					static_cast<unsigned>(port_heap_end), static_cast<unsigned>(PortStore::inUse >> 10), static_cast<unsigned>(PortStore::loaded),
					static_cast<unsigned>(PortStore::evicted), static_cast<unsigned>(PortConfig::ships), static_cast<unsigned>(PortConfig::mostShips),
					static_cast<unsigned>(PortConfig::shots), PortConfig::place ? PortConfig::place->c_str() : "-");
				PortConfig::mostShips = PortConfig::ships;
				static u gaps = 0;
				if(in.gaps != gaps)
					printf("STICK: %u short gaps bridged, the longest %u ms\n", in.gaps - gaps, in.gapMs);
				gaps = in.gaps;
				slowest = 99;
				all = piece = 0;
			}
		}
		return steps;
	}



	void DrawSpeed()
	{
		if(!Present())
			return;
		if(const char *trouble = PortStore::Trouble())
			FontSet::Get(14).Draw(trouble, Point(-270., Screen::Top() + 24.), Color(1.f, .7f, .2f, 1.f));
		if(!showSpeed)
			return;
		char line[80];
		snprintf(line, sizeof(line), "%u pictures/s, processor %u%%, pictures in memory %u KB", static_cast<unsigned>(speed),
			static_cast<unsigned>(load), static_cast<unsigned>(PortStore::inUse >> 10));
		FontSet::Get(14).Draw(line, Point(-230., Screen::Top() + 4.), Color(.8f, 1.f));
	}



	uint32_t Micros()
	{
		return now();
	}



	const char *ToCard(const string &block)
	{
		if(noFile)
			return noFile;
		// Pictures that are just coming from the card first.
		PortStore::Settle();
		const u before = sd.again;
		const char *why = saveWrite(block.data(), block.size());
		// Every failed try, also when the save succeeded in the end: this tells what kind of trouble it is.
		// A failure that is tried again and again is told once.
		static string last;
		if(why && last == why)
			return why;
		last = why ? why : "";
		static const char *const STAGE[] = {"before the command", "at the command", "at block", "at the end, block"};
		if(sd.slips || sd.again != before)
			printf("CARD: %u failed tries, a new start of the card tried %u times\n", sd.slips, sd.again - before);
		for(u i = 0; i < min<u>(sd.slips, 4); ++i)
		{
			const slip &s = sd.slip[i];
			printf("CARD: %s %s %u of %u, answer %02x, state %04x, after %u us\n", sdText[s.error], STAGE[s.stage & 3], s.block, s.count, s.said, s.status, s.us);
		}
		if(why)
			printf("NOT SAVED on the card: %s\n", why);
		else
		{
			printf("SAVED on the card: number %u, %u bytes, %u ms\n", saves.number, saves.bytes, saves.time / 1000);
			if(const u d = saves.dated)
				printf("DATED %04u-%02u-%02u %02u:%02u:%02u\n", (d >> 25) + 1980, d >> 21 & 15, d >> 16 & 31, d >> 11 & 31, d >> 5 & 63, (d & 31) * 2);
			else if(saves.undated && IO(0x58) >= CLOCK_CORE)
				printf("NOT DATED: %s\n", saves.undated);
		}
		return why;
	}



	void Restart(const string &keep, const char *why)
	{
		PortStore::Settle();
		inputStop();
		for(u i = 0; i < 16; ++i)
			sndStop(i);
		while(IO(4) & 1) {}
		const uint32_t text = keep.size(), size = text + strlen(why), at = (HW_LOG - size) & ~63u;
		memmove(reinterpret_cast<void *>(at), keep.data(), text);
		memcpy(reinterpret_cast<void *>(at + text), why, size - text);
		register uint32_t a0 __asm__("a0") = HW_KEEP;
		register uint32_t a1 __asm__("a1") = at;
		register uint32_t a2 __asm__("a2") = size;
		__asm__ volatile(".word 0x0000100F\n .word 0x0000500F\n li t0, 0x1000\n jr t0" :: "r"(a0), "r"(a1), "r"(a2) : "t0", "memory");
		__builtin_unreachable();
	}



	void Leave()
	{
		printf("LEAVE for the C64 core\n");
		PortStore::Settle();
		inputStop();
		for(u i = 0; i < 16; ++i)
			sndStop(i);
		while(IO(4) & 1) {}
		// The card shares its lines with the flash chip that the new core comes from: one byte with nobody selected makes it let go.
		IO(0x48) = 4;
		while(IO(0x48) & 1) {}
		IO(0x44) = 255;
		while(IO(0x48) & 1) {}
		IO(0x20) = 1 | 1 << 8;
		for(;;) {}
	}
}



// After a fault: the heap may be broken, so only what was packed at the last saving is taken along.
void PortCoreAgain(const char *why)
{
	PortCore::Restart(PortReload::saved, why);
}
#endif
