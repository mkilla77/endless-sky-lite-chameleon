#pragma once
#include "../../soft/fat.h"
#include "../../soft/input.h"
#include "../../soft/snd.h"
#include "../../soft/text.h"
#define SCREEN 0x1D90000u
#define SCREEN2 0x1E7A600u
#define LOGS 0x1D70000u                           /* 128 KB below the screens: the game's heap must not come here */
#define OUTSIZE 0x10000u
#define SOUNDS 0x10000u                           /* and 64 KB below them for sounds */
extern struct run { u brk, outN, markN, sumN, check, lastFb, exited, code, bad, badCall, start, usHigh, usLast, blitStart, frames, maxMs; } g;
struct found { u errors, addr, got, want, bits; };
u sum(u a, u bytes, u mask); void fill(u from, u to, u kind, u seed); void compare(u from, u to, u kind, u seed, struct found *f);
void play(u gp, u sp, u a0, u pc, u check, u heap, u hwRun);
u background(u sector, u count, u to, u list, vu *r); /* reads while the CPU counts and the blitter draws the list (0 = none) */
void menuStart(void); void menuTick(void); u menuDo(u key); extern u hurry; extern char results[][COLS + 2]; /* the menu's result lines as text */
