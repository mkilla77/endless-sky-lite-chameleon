// ES-lite port, Stage 3d: input for Endless Sky's SDL calls (see PortInput.h). CC0.
#include "PortInput.h"

#include <cstring>

namespace {
	constexpr unsigned QUEUE = 128;
	SDL_Event queue[QUEUE];
	unsigned first = 0, count = 0;

	Uint8 state[512];
	unsigned mod = 0;
	unsigned buttons = 0;
	bool wantsText = false;
	Uint32 steps = 0;

	// Key repeat as on a PC: after half a second, then 30 times a second.
	SDL_Keycode held = 0;
	int heldSteps = 0;

	int clicks = 0, clickX = 0, clickY = 0, clickButton = 0;
	Uint32 clickTime = 0;

	const struct { SDL_Keycode key; const char *name; } NAMES[] = {
		{SDLK_RETURN, "Return"}, {SDLK_ESCAPE, "Escape"}, {SDLK_BACKSPACE, "Backspace"}, {SDLK_TAB, "Tab"},
		{SDLK_SPACE, "Space"}, {SDLK_DELETE, "Delete"}, {SDLK_CAPSLOCK, "CapsLock"}, {SDLK_INSERT, "Insert"},
		{SDLK_HOME, "Home"}, {SDLK_PAGEUP, "PageUp"}, {SDLK_END, "End"}, {SDLK_PAGEDOWN, "PageDown"},
		{SDLK_RIGHT, "Right"}, {SDLK_LEFT, "Left"}, {SDLK_DOWN, "Down"}, {SDLK_UP, "Up"},
		{SDLK_KP_DIVIDE, "Keypad /"}, {SDLK_KP_MULTIPLY, "Keypad *"}, {SDLK_KP_MINUS, "Keypad -"},
		{SDLK_KP_PLUS, "Keypad +"}, {SDLK_KP_ENTER, "Keypad Enter"}, {SDLK_KP_PERIOD, "Keypad ."},
		{SDLK_KP_1, "Keypad 1"}, {SDLK_KP_2, "Keypad 2"}, {SDLK_KP_3, "Keypad 3"}, {SDLK_KP_4, "Keypad 4"},
		{SDLK_KP_5, "Keypad 5"}, {SDLK_KP_6, "Keypad 6"}, {SDLK_KP_7, "Keypad 7"}, {SDLK_KP_8, "Keypad 8"},
		{SDLK_KP_9, "Keypad 9"}, {SDLK_KP_0, "Keypad 0"},
		{SDL_SCANCODE_TO_KEYCODE(58), "F1"}, {SDL_SCANCODE_TO_KEYCODE(59), "F2"}, {SDL_SCANCODE_TO_KEYCODE(60), "F3"},
		{SDL_SCANCODE_TO_KEYCODE(61), "F4"}, {SDL_SCANCODE_TO_KEYCODE(62), "F5"}, {SDL_SCANCODE_TO_KEYCODE(63), "F6"},
		{SDL_SCANCODE_TO_KEYCODE(64), "F7"}, {SDL_SCANCODE_TO_KEYCODE(65), "F8"}, {SDL_SCANCODE_TO_KEYCODE(66), "F9"},
		{SDL_SCANCODE_TO_KEYCODE(67), "F10"}, {SDL_SCANCODE_TO_KEYCODE(68), "F11"}, {SDL_SCANCODE_TO_KEYCODE(69), "F12"},
		{SDL_SCANCODE_TO_KEYCODE(224), "Left Ctrl"}, {SDL_SCANCODE_TO_KEYCODE(225), "Left Shift"},
		{SDL_SCANCODE_TO_KEYCODE(226), "Left Alt"}, {SDL_SCANCODE_TO_KEYCODE(228), "Right Ctrl"},
		{SDL_SCANCODE_TO_KEYCODE(229), "Right Shift"}, {SDL_SCANCODE_TO_KEYCODE(230), "Right Alt"},
	};

	unsigned ModOf(SDL_Keycode key)
	{
		switch(key)
		{
			case SDL_SCANCODE_TO_KEYCODE(224): return KMOD_LCTRL;
			case SDL_SCANCODE_TO_KEYCODE(225): return KMOD_LSHIFT;
			case SDL_SCANCODE_TO_KEYCODE(226): return KMOD_LALT;
			case SDL_SCANCODE_TO_KEYCODE(228): return KMOD_RCTRL;
			case SDL_SCANCODE_TO_KEYCODE(229): return KMOD_RSHIFT;
			case SDL_SCANCODE_TO_KEYCODE(230): return KMOD_RALT;
		}
		return 0;
	}

	// The character a key types on a US keyboard, 0 for none.
	char Typed(SDL_Keycode key)
	{
		if(key >= SDLK_KP_1 && key <= SDLK_KP_9)
			return static_cast<char>('1' + (key - SDLK_KP_1));
		if(key == SDLK_KP_0)
			return '0';
		if(key < ' ' || key > '~')
			return 0;
		const char c = static_cast<char>(key);
		const bool shift = mod & KMOD_SHIFT;
		if(c >= 'a' && c <= 'z')
			return shift != !!(mod & KMOD_CAPS) ? static_cast<char>(c - 'a' + 'A') : c;
		if(!shift)
			return c;
		static const char LOWER[] = "`1234567890-=[]\\;',./", UPPER[] = "~!@#$%^&*()_+{}|:\"<>?";
		const char *at = strchr(LOWER, c);
		return at ? UPPER[at - LOWER] : c;
	}

	void SendKey(SDL_Keycode key, bool down, bool repeat)
	{
		SDL_Event e;
		memset(&e, 0, sizeof(e));
		e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
		e.key.state = down;
		e.key.repeat = repeat;
		e.key.keysym.sym = key;
		e.key.keysym.scancode = SDL_GetScancodeFromKey(key);
		e.key.keysym.mod = static_cast<Uint16>(mod);
		SDL_PushEvent(&e);
		const char c = Typed(key);
		if(down && wantsText && c && !(mod & (KMOD_CTRL | KMOD_ALT)))
		{
			memset(&e, 0, sizeof(e));
			e.type = SDL_TEXTINPUT;
			e.text.text[0] = c;
			SDL_PushEvent(&e);
		}
	}
}



namespace PortInput {
	int mouseX = 512, mouseY = 384;
	int mouseIdle = 0;
	unsigned long lost = 0;



	void Key(SDL_Keycode key, bool down)
	{
		if(!key)
			return;
		Uint8 &s = state[SDL_GetScancodeFromKey(key)];
		if(s == down)
			return;
		s = down;
		const unsigned bit = ModOf(key);
		mod = down ? mod | bit : mod & ~bit;
		if(key == SDLK_CAPSLOCK && down)
			mod ^= KMOD_CAPS;
		if(down && !bit)
		{
			held = key;
			heldSteps = 0;
		}
		else if(key == held)
			held = 0;
		SendKey(key, down, false);
	}



	void MouseTo(int x, int y)
	{
		x = x < 0 ? 0 : x > 1023 ? 1023 : x;
		y = y < 0 ? 0 : y > 767 ? 767 : y;
		if(x == mouseX && y == mouseY)
			return;
		SDL_Event e;
		memset(&e, 0, sizeof(e));
		e.type = SDL_MOUSEMOTION;
		e.motion.state = buttons;
		e.motion.x = x;
		e.motion.y = y;
		e.motion.xrel = x - mouseX;
		e.motion.yrel = y - mouseY;
		mouseX = x;
		mouseY = y;
		mouseIdle = 0;
		// Several movements in one step become one event.
		if(count)
		{
			SDL_Event &last = queue[(first + count - 1) % QUEUE];
			if(last.type == SDL_MOUSEMOTION && last.motion.state == buttons)
			{
				e.motion.xrel += last.motion.xrel;
				e.motion.yrel += last.motion.yrel;
				last = e;
				return;
			}
		}
		SDL_PushEvent(&e);
	}



	void MouseMove(int dx, int dy)
	{
		MouseTo(mouseX + dx, mouseY + dy);
	}



	void Button(int button, bool down)
	{
		const unsigned bit = SDL_BUTTON(button);
		if(!!(buttons & bit) == down)
			return;
		buttons ^= bit;
		mouseIdle = 0;
		if(down)
		{
			// A second click at the same place within half a second is a double click.
			const bool again = button == clickButton && steps - clickTime < 30 && abs(mouseX - clickX) < 5 && abs(mouseY - clickY) < 5;
			clicks = again ? clicks + 1 : 1;
			clickButton = button;
			clickTime = steps;
			clickX = mouseX;
			clickY = mouseY;
		}
		SDL_Event e;
		memset(&e, 0, sizeof(e));
		e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
		e.button.button = static_cast<Uint8>(button);
		e.button.state = down;
		e.button.clicks = static_cast<Uint8>(clicks);
		e.button.x = mouseX;
		e.button.y = mouseY;
		SDL_PushEvent(&e);
	}



	void Wheel(int n)
	{
		if(!n)
			return;
		mouseIdle = 0;
		SDL_Event e;
		memset(&e, 0, sizeof(e));
		e.type = SDL_MOUSEWHEEL;
		e.wheel.y = n;
		SDL_PushEvent(&e);
	}



	void Step()
	{
		++steps;
		++mouseIdle;
		// No repeats in store: a slow picture must not make a list scroll on after the key is up.
		if(held && ++heldSteps >= 30 && !(heldSteps & 1) && !count)
			SendKey(held, true, true);
	}



	bool NextIsPress()
	{
		const Uint32 type = count ? queue[first].type : 0;
		return type == SDL_KEYDOWN || type == SDL_MOUSEBUTTONDOWN || type == SDL_MOUSEWHEEL;
	}



	SDL_Keycode Named(const char *name)
	{
		for(const auto &n : NAMES)
			if(!strcmp(n.name, name))
				return n.key;
		if(name[0] && !name[1])
			return name[0] >= 'A' && name[0] <= 'Z' ? name[0] - 'A' + 'a' : name[0];
		return 0;
	}
}



const Uint8 *SDL_GetKeyboardState(int *numkeys)
{
	if(numkeys)
		*numkeys = 512;
	return state;
}



SDL_Keymod SDL_GetModState(void)
{
	return static_cast<SDL_Keymod>(mod);
}



Uint32 SDL_GetMouseState(int *x, int *y)
{
	if(x)
		*x = PortInput::mouseX;
	if(y)
		*y = PortInput::mouseY;
	return buttons;
}



// Not SDL's own numbers: characters as they are, other keys from 256 on. ES only uses them for the array above.
SDL_Scancode SDL_GetScancodeFromKey(SDL_Keycode key)
{
	return key & 1 << 30 ? 256 + (key & 255) : key & 255;
}



SDL_Keycode SDL_GetKeyFromName(const char *name)
{
	return name ? PortInput::Named(name) : 0;
}



const char *SDL_GetKeyName(SDL_Keycode key)
{
	for(const auto &n : NAMES)
		if(n.key == key)
			return n.name;
	static char name[2];
	if(key <= ' ' || key > '~')
		return "";
	name[0] = static_cast<char>(key >= 'a' && key <= 'z' ? key - 'a' + 'A' : key);
	return name;
}



Uint32 SDL_GetTicks(void)
{
	return steps * 50 / 3;
}



int SDL_PushEvent(SDL_Event *event)
{
	if(count == QUEUE)
	{
		++PortInput::lost;
		return 0;
	}
	queue[(first + count++) % QUEUE] = *event;
	return 1;
}



int SDL_PollEvent(SDL_Event *event)
{
	if(!count)
		return 0;
	*event = queue[first];
	first = (first + 1) % QUEUE;
	--count;
	return 1;
}



void SDL_StartTextInput(void)
{
	wantsText = true;
}



void SDL_StopTextInput(void)
{
	wantsText = false;
}



void SDL_WarpMouseInWindow(SDL_Window *, int x, int y)
{
	PortInput::MouseTo(x, y);
}
