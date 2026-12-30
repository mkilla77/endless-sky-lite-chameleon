// ES-lite port: the subset of SDL2 that Endless Sky's game and UI code uses,
// as types, constants (SDL2's own values) and few functions. Input comes from
// PortInput.cpp: a test script, or the core's keyboard, mouse and joystick drivers.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t Uint8;
typedef uint16_t Uint16;
typedef uint32_t Uint32;
typedef uint64_t Uint64;
typedef int8_t Sint8;
typedef int16_t Sint16;
typedef int32_t Sint32;
typedef int64_t Sint64;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

#define SDL_MAJOR_VERSION 2
#define SDL_MINOR_VERSION 30
#define SDL_PATCHLEVEL 0
#define SDL_VERSIONNUM(X, Y, Z) ((X) * 1000 + (Y) * 100 + (Z))
#define SDL_COMPILEDVERSION SDL_VERSIONNUM(SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL)
#define SDL_VERSION_ATLEAST(X, Y, Z) (SDL_COMPILEDVERSION >= SDL_VERSIONNUM(X, Y, Z))

typedef struct SDL_Window SDL_Window;
typedef int SDL_Keycode; // SDL2 uses Sint32; ES declares Command(int)
typedef int SDL_Scancode;

typedef enum {
	KMOD_NONE = 0x0000, KMOD_LSHIFT = 0x0001, KMOD_RSHIFT = 0x0002, KMOD_LCTRL = 0x0040, KMOD_RCTRL = 0x0080,
	KMOD_LALT = 0x0100, KMOD_RALT = 0x0200, KMOD_LGUI = 0x0400, KMOD_RGUI = 0x0800, KMOD_NUM = 0x1000,
	KMOD_CAPS = 0x2000, KMOD_MODE = 0x4000, KMOD_SCROLL = 0x8000,
	KMOD_CTRL = KMOD_LCTRL | KMOD_RCTRL, KMOD_SHIFT = KMOD_LSHIFT | KMOD_RSHIFT,
	KMOD_ALT = KMOD_LALT | KMOD_RALT, KMOD_GUI = KMOD_LGUI | KMOD_RGUI
} SDL_Keymod;

#define SDL_SCANCODE_TO_KEYCODE(X) ((X) | (1 << 30))
enum {
	SDLK_UNKNOWN = 0, SDLK_RETURN = '\r', SDLK_ESCAPE = 27, SDLK_BACKSPACE = '\b', SDLK_TAB = '\t',
	SDLK_SPACE = ' ', SDLK_PLUS = '+', SDLK_MINUS = '-', SDLK_EQUALS = '=', SDLK_BACKQUOTE = '`',
	SDLK_DELETE = 127,
	SDLK_0 = '0', SDLK_1, SDLK_2, SDLK_3, SDLK_4, SDLK_5, SDLK_6, SDLK_7, SDLK_8, SDLK_9,
	SDLK_a = 'a', SDLK_b, SDLK_c, SDLK_d, SDLK_e, SDLK_f, SDLK_g, SDLK_h, SDLK_i, SDLK_j, SDLK_k, SDLK_l,
	SDLK_m, SDLK_n, SDLK_o, SDLK_p, SDLK_q, SDLK_r, SDLK_s, SDLK_t, SDLK_u, SDLK_v, SDLK_w, SDLK_x, SDLK_y, SDLK_z,
	SDLK_CAPSLOCK = SDL_SCANCODE_TO_KEYCODE(57),
	SDLK_INSERT = SDL_SCANCODE_TO_KEYCODE(73), SDLK_HOME = SDL_SCANCODE_TO_KEYCODE(74),
	SDLK_PAGEUP = SDL_SCANCODE_TO_KEYCODE(75), SDLK_END = SDL_SCANCODE_TO_KEYCODE(77),
	SDLK_PAGEDOWN = SDL_SCANCODE_TO_KEYCODE(78), SDLK_RIGHT = SDL_SCANCODE_TO_KEYCODE(79),
	SDLK_LEFT = SDL_SCANCODE_TO_KEYCODE(80), SDLK_DOWN = SDL_SCANCODE_TO_KEYCODE(81),
	SDLK_UP = SDL_SCANCODE_TO_KEYCODE(82),
	SDLK_KP_DIVIDE = SDL_SCANCODE_TO_KEYCODE(84), SDLK_KP_MULTIPLY = SDL_SCANCODE_TO_KEYCODE(85),
	SDLK_KP_MINUS = SDL_SCANCODE_TO_KEYCODE(86), SDLK_KP_PLUS = SDL_SCANCODE_TO_KEYCODE(87),
	SDLK_KP_ENTER = SDL_SCANCODE_TO_KEYCODE(88),
	SDLK_KP_1 = SDL_SCANCODE_TO_KEYCODE(89), SDLK_KP_2 = SDL_SCANCODE_TO_KEYCODE(90),
	SDLK_KP_3 = SDL_SCANCODE_TO_KEYCODE(91), SDLK_KP_4 = SDL_SCANCODE_TO_KEYCODE(92),
	SDLK_KP_5 = SDL_SCANCODE_TO_KEYCODE(93), SDLK_KP_6 = SDL_SCANCODE_TO_KEYCODE(94),
	SDLK_KP_7 = SDL_SCANCODE_TO_KEYCODE(95), SDLK_KP_8 = SDL_SCANCODE_TO_KEYCODE(96),
	SDLK_KP_9 = SDL_SCANCODE_TO_KEYCODE(97), SDLK_KP_0 = SDL_SCANCODE_TO_KEYCODE(98),
	SDLK_KP_PERIOD = SDL_SCANCODE_TO_KEYCODE(99), SDLK_KP_POWER = SDL_SCANCODE_TO_KEYCODE(102),
	SDLK_KP_EQUALS = SDL_SCANCODE_TO_KEYCODE(103), SDLK_KP_COMMA = SDL_SCANCODE_TO_KEYCODE(133),
	SDLK_KP_LEFTPAREN = SDL_SCANCODE_TO_KEYCODE(182), SDLK_KP_RIGHTPAREN = SDL_SCANCODE_TO_KEYCODE(183),
	SDLK_KP_LEFTBRACE = SDL_SCANCODE_TO_KEYCODE(184), SDLK_KP_RIGHTBRACE = SDL_SCANCODE_TO_KEYCODE(185),
	SDLK_KP_A = SDL_SCANCODE_TO_KEYCODE(188), SDLK_KP_B = SDL_SCANCODE_TO_KEYCODE(189),
	SDLK_KP_C = SDL_SCANCODE_TO_KEYCODE(190), SDLK_KP_D = SDL_SCANCODE_TO_KEYCODE(191),
	SDLK_KP_E = SDL_SCANCODE_TO_KEYCODE(192), SDLK_KP_F = SDL_SCANCODE_TO_KEYCODE(193),
	SDLK_KP_PERCENT = SDL_SCANCODE_TO_KEYCODE(196), SDLK_KP_LESS = SDL_SCANCODE_TO_KEYCODE(197),
	SDLK_KP_GREATER = SDL_SCANCODE_TO_KEYCODE(198), SDLK_KP_AMPERSAND = SDL_SCANCODE_TO_KEYCODE(199),
	SDLK_KP_VERTICALBAR = SDL_SCANCODE_TO_KEYCODE(201), SDLK_KP_COLON = SDL_SCANCODE_TO_KEYCODE(203),
	SDLK_KP_HASH = SDL_SCANCODE_TO_KEYCODE(204), SDLK_KP_SPACE = SDL_SCANCODE_TO_KEYCODE(205),
	SDLK_KP_AT = SDL_SCANCODE_TO_KEYCODE(206), SDLK_KP_EXCLAM = SDL_SCANCODE_TO_KEYCODE(207),
	SDLK_AC_BACK = SDL_SCANCODE_TO_KEYCODE(270)
};

typedef enum {
	SDL_FIRSTEVENT = 0, SDL_QUIT = 0x100, SDL_WINDOWEVENT = 0x200, SDL_KEYDOWN = 0x300, SDL_KEYUP,
	SDL_TEXTEDITING, SDL_TEXTINPUT, SDL_MOUSEMOTION = 0x400, SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP,
	SDL_MOUSEWHEEL, SDL_USEREVENT = 0x8000, SDL_LASTEVENT = 0xFFFF
} SDL_EventType;

enum {
	SDL_WINDOWEVENT_NONE, SDL_WINDOWEVENT_SHOWN, SDL_WINDOWEVENT_HIDDEN, SDL_WINDOWEVENT_EXPOSED,
	SDL_WINDOWEVENT_MOVED, SDL_WINDOWEVENT_RESIZED, SDL_WINDOWEVENT_SIZE_CHANGED
};

#define SDL_RELEASED 0
#define SDL_PRESSED 1
#define SDL_BUTTON(X) (1 << ((X) - 1))
#define SDL_BUTTON_LEFT 1
#define SDL_BUTTON_MIDDLE 2
#define SDL_BUTTON_RIGHT 3
#define SDL_BUTTON_X1 4
#define SDL_BUTTON_X2 5
#define SDL_BUTTON_LMASK SDL_BUTTON(SDL_BUTTON_LEFT)
#define SDL_BUTTON_MMASK SDL_BUTTON(SDL_BUTTON_MIDDLE)
#define SDL_BUTTON_RMASK SDL_BUTTON(SDL_BUTTON_RIGHT)

typedef struct SDL_Keysym { SDL_Scancode scancode; SDL_Keycode sym; Uint16 mod; Uint32 unused; } SDL_Keysym;
typedef struct SDL_KeyboardEvent {
	Uint32 type, timestamp, windowID;
	Uint8 state, repeat, padding2, padding3;
	SDL_Keysym keysym;
} SDL_KeyboardEvent;
typedef struct SDL_TextInputEvent { Uint32 type, timestamp, windowID; char text[32]; } SDL_TextInputEvent;
typedef struct SDL_MouseMotionEvent {
	Uint32 type, timestamp, windowID, which, state;
	Sint32 x, y, xrel, yrel;
} SDL_MouseMotionEvent;
typedef struct SDL_MouseButtonEvent {
	Uint32 type, timestamp, windowID, which;
	Uint8 button, state, clicks, padding1;
	Sint32 x, y;
} SDL_MouseButtonEvent;
typedef struct SDL_MouseWheelEvent {
	Uint32 type, timestamp, windowID, which;
	Sint32 x, y;
	Uint32 direction;
	float preciseX, preciseY;
} SDL_MouseWheelEvent;
typedef struct SDL_WindowEvent {
	Uint32 type, timestamp, windowID;
	Uint8 event, padding1, padding2, padding3;
	Sint32 data1, data2;
} SDL_WindowEvent;
typedef struct SDL_UserEvent { Uint32 type, timestamp, windowID; Sint32 code; void *data1, *data2; } SDL_UserEvent;
typedef union SDL_Event {
	Uint32 type;
	SDL_KeyboardEvent key;
	SDL_TextInputEvent text;
	SDL_MouseMotionEvent motion;
	SDL_MouseButtonEvent button;
	SDL_MouseWheelEvent wheel;
	SDL_WindowEvent window;
	SDL_UserEvent user;
	Uint8 padding[56];
} SDL_Event;

static inline const char *SDL_GetError(void) { return ""; }
static inline void SDL_free(void *p) { free(p); }
static inline char *SDL_GetClipboardText(void) { char *s = (char *)malloc(1); if(s) s[0] = 0; return s; }
static inline int SDL_SetClipboardText(const char *) { return 0; }
static inline SDL_bool SDL_HasClipboardText(void) { return SDL_FALSE; }
static inline SDL_Window *SDL_GetKeyboardFocus(void) { return 0; }
// Keyboard, mouse and events: port/src/PortInput.cpp.
const Uint8 *SDL_GetKeyboardState(int *numkeys);
SDL_Keymod SDL_GetModState(void);
Uint32 SDL_GetMouseState(int *x, int *y);
SDL_Scancode SDL_GetScancodeFromKey(SDL_Keycode key);
SDL_Keycode SDL_GetKeyFromName(const char *name);
const char *SDL_GetKeyName(SDL_Keycode key);
Uint32 SDL_GetTicks(void);
int SDL_PushEvent(SDL_Event *event);
int SDL_PollEvent(SDL_Event *event);
static inline Uint32 SDL_RegisterEvents(int n)
{
	static Uint32 next = SDL_USEREVENT;
	Uint32 first = next;
	next += (Uint32)n;
	return first;
}
void SDL_StartTextInput(void);
void SDL_StopTextInput(void);
void SDL_WarpMouseInWindow(SDL_Window *, int x, int y);
