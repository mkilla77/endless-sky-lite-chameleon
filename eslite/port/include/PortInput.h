// ES-lite port, Stage 3d: keyboard, mouse and joystick for Endless Sky's SDL calls (port/include/SDL2/SDL.h).
// Whoever has the devices (the test script in game/, the drivers on the core) calls these functions.
#pragma once

#include <SDL2/SDL.h>

namespace PortInput {
	// A key goes down or up. Printable keys also send text while the game asks for it.
	void Key(SDL_Keycode key, bool down);
	// The mouse is at this place of ES's 1024 x 768 screen, from the top left.
	void MouseTo(int x, int y);
	void MouseMove(int dx, int dy);
	// SDL_BUTTON_LEFT ..., and the wheel (up is positive).
	void Button(int button, bool down);
	void Wheel(int steps);
	// Once per logic step: key repeat, the clock for double clicks.
	void Step();
	// The key with this name ("Left", "Return", "a"), 0 if there is none.
	SDL_Keycode Named(const char *name);
	// The next event in the queue is a key, a click or the wheel.
	bool NextIsPress();
	extern int mouseX, mouseY;
	// Steps since the mouse moved or was clicked last: the pointer is hidden in flight after a while.
	extern int mouseIdle;
	extern unsigned long lost;     // events that found no room
}
