/* Keyboards, mouse and joysticks. CC0. */
#pragma once
#include "hw.h"
extern struct input { int mouse, wheel, x, y; u buttons, packets, keyBytes, parity, lastKey[4], bytes, gaps, gapMs; } in; /* mouse: 0 none, 1 found, 2 with a wheel; bytes: from the mouse; gaps: short gaps in what a joystick holds, and the longest */
void inputStart(void);                            /* switches the interrupt on and looks for a mouse (up to 1 s when one is there) */
void inputStop(void); void inputResume(void);     /* interrupt off, on again */
u inputKey(void);                                 /* handles what has arrived; returns a key that was just pressed on any keyboard (as a capital letter, 13, 27, 8, or 128 + n for F1-F8), 0 = none */
u inputCode(void);                                /* the next byte of a PS/2 keyboard (set 2): the code | 256 key up | 512 after E0; 0 = none. Deals with the mouse on the way */
extern void (*inputTrap)(void); void inputArrived(void); /* for programs with a trap routine of their own: put it into inputTrap, it calls inputArrived for an interrupt */
u inputSticks(void);                              /* all four joysticks, a byte each as below, without the short gaps of worn contacts, and with every touch since the last call */
static inline u joystick(u n) { return ~(IO(0x24) >> 8 * n) & 127; } /* 1 = up, 2 down, 4 left, 8 right, 16 fire, 32 and 64 more buttons */
