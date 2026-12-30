#include "input.h"
/* Keyboard and mouse have a store each: a mouse sends 300 bytes a second, and a program that is busy for half a second (saving, loading) must not lose the release of
   a key among them. A byte of the mouse is kept with its time (23 bits of the microseconds), so that a pause of the program is not taken for a pause of the mouse. */
enum { KEYS = 512, MICE = 1024 };
struct input in; static volatile u16 ring[KEYS]; static volatile u mice[MICE]; static volatile u head, mhead; static u tail, mtail, up, ext, mn, mb[4], mt; static u keys[2] = {~0u, ~0u};
/* Joysticks, 500 times a second: the contacts of an old stick let go for some milliseconds again and again (seen on the board 2026-12-30), so a line counts as released only
   after 24 ms. A touch shorter than a picture is kept until the program has asked. gap: a counter of 4 bits for each line, one bit in each word. */
static volatile u held, touched; static u gap[4];
static inline __attribute__((always_inline)) void sticks(void) {
	u raw = ~IO(0x24) & 0x7F7F7F7F, back = raw & (gap[0] | gap[1] | gap[2] | gap[3]);
	if(back) { u n = 0, c = back; for(u k = 4; k--; ) if(c & gap[k]) { n |= 1 << k; c &= gap[k]; } ++in.gaps; if(n * 2 > in.gapMs) in.gapMs = n * 2; }
	u away = held & ~raw, c = away; for(u k = 0; k < 4; ++k) { u t = gap[k] & c; gap[k] = (gap[k] ^ c) & away; c = t; }
	u gone = gap[2] & gap[3]; gap[2] &= ~gone; gap[3] &= ~gone; held = (held | raw) & ~gone; touched |= raw;
}
u inputSticks(void) { u t = touched; touched = 0; return held | t; }
static inline __attribute__((always_inline)) void take(void) { if(IO(0x1C) & 8) sticks(); u v = IO(0x34); if(v & 256) { ring[head % KEYS] = v; ++head; } v = IO(0x38); if(v & 256) { mice[mhead % MICE] = now() << 9 | (v >> 1 & 256) | (v & 255); ++mhead; } }
__attribute__((interrupt("machine"), aligned(4))) static void arrived(void) { take(); }
void inputArrived(void) { take(); }
void (*inputTrap)(void) = arrived;
/* ---- to a PS/2 device: the host pulls the clock low, then the data line (start bit), then lets the clock go; the device gives 11 clocks */
static u level(u line, u want, u us) { u t = now(); while((IO(0x3C) >> line & 1) != want) if(now() - t > us) return 0; return 1; }
static u send(u dev, u v) { /* dev 0 keyboard, 2 mouse */
	u c = 1u << dev, d = 2u << dev, t = now(), p = 1, ok = 1; IO(0x3C) = 15 & ~c; while(now() - t < 130) ; IO(0x3C) = 15 & ~(c | d); while(now() - t < 150) ; IO(0x3C) = 15 & ~d;
	ok = level(dev, 1, 100); /* our own wish needs some microseconds through the board's shift register */
	for(u i = 0; i < 10 && ok; ++i) { u b = i < 8 ? v >> i & 1 : i == 8 ? p : 1; p ^= b; if((ok = level(dev, 0, i ? 1000 : 16000))) { IO(0x3C) = b ? 15 : 15 & ~d; ok = level(dev, 1, 1000); } }
	if(ok) ok = level(dev, 0, 1000) && !(IO(0x3C) >> dev >> 1 & 1) && level(dev, 1, 1000);
	IO(0x3C) = 15; u r = 0x34 + 2 * dev; (void)IO(r); return ok; /* the receiver has seen our own bits as a byte: away with it */
}
static int answer(u dev, u us) { u t = now(), v; while(!((v = IO(0x34 + 2 * dev)) & 256)) if(now() - t > us) return -1; return v & 255; }
static u ask(u dev, u v) { return send(dev, v) && answer(dev, 30000) == 0xFA; }
static void findMouse(void) {
	in.mouse = 0; mn = 0; if(!ask(2, 0xFF)) return;
	if(answer(2, 900000) != 0xAA) return; answer(2, 30000); static const u8 knock[7] = {0xF3, 200, 0xF3, 100, 0xF3, 80, 0xF2}; u ok = 1; for(u i = 0; i < 7; ++i) ok &= ask(2, knock[i]);
	int id = answer(2, 30000); if(ok && ask(2, 0xF4)) in.mouse = id == 3 ? 2 : 1;
}
void inputStop(void) { IO(0x1C) = 0; IO(0x4C) = 0; __asm__ volatile("csrc mstatus, 8"); }
void inputResume(void) { u e = 1 << 11; __asm__ volatile("csrw mtvec, %0\n csrs mie, %1\n csrs mstatus, 8" :: "r"(inputTrap), "r"(e)); IO(0x4C) = 2000; IO(0x1C) = 12; }
void inputStart(void) { inputStop(); IO(0x3C) = 15; (void)IO(0x34); (void)IO(0x38); if(!in.x) { in.x = 400; in.y = 300; } findMouse(); up = ext = mn = 0; tail = head; mtail = mhead; inputResume(); }

static const char set2[] = {0,137,0,133,131,129,130,140, 0,138,136,134,132,9,'~',0, 0,0,0,0,0,'Q','1',0, 0,0,'Z','S','A','W','2',0, 0,'C','X','D','E','4','3',0, 0,' ','V','F','T','R','5',0, 0,'N','B','H','G','Y','6',0,
	0,0,'M','J','U','7','8',0, 0,',','K','I','O','0','9',0, 0,'.','/','L',';','P','-',0, 0,0,'\'',0,'[','=',0,0, 0,0,13,']',0,'\\',0,0, 0,0,0,0,0,0,8,0, 0,'1',0,'4','7',0,0,0, '0','.','2','5','6','8',27,0, 0,'+','3','-','*','9',0,0, 0,0,0,135};
static const char c64[65] = "\x08\x0D\x01\x87\x81\x83\x85\x02" "3WA4ZSE\x03" "5RD6CFTX" "7YG8BHUV" "9IJ0MKON" "+PL-.:@," "\\*;\x04\x03=^/" "1_\x05" "2 \x06Q\x1B";
static void mouseByte(u e) {
	u v = e & 255, t = e >> 9; if((t - mt & 0x7FFFFF) > 60000) mn = 0; mt = t; ++in.bytes; if(e & 256) ++in.parity;
	if(!in.mouse || (!mn && !(v & 8))) { static u last; if(last == 0xAA && !v && !in.mouse) { inputStart(); } last = v; return; } /* AA 00: a mouse was just plugged in */
	mb[mn++] = v; if(mn < (in.mouse == 2 ? 4u : 3u)) return; mn = 0; ++in.packets; u f = mb[0]; if(mb[0] == 0xAA && !mb[1]) { in.mouse = 0; return; }
	in.buttons = f & 7; if(!(f & 0xC0)) { in.x += (int)mb[1] - (int)(f << 4 & 256); in.y -= (int)mb[2] - (int)(f << 3 & 256); }
	if(in.mouse == 2) in.wheel -= (int)(signed char)(mb[3] << 4) >> 4;
	in.x = in.x < 0 ? 0 : in.x > 799 ? 799 : in.x; in.y = in.y < 0 ? 0 : in.y > 599 ? 599 : in.y;
}
u inputCode(void) {
	while(mtail != mhead) {
		/* too many: away with the oldest, but only whole packets, so that the next byte is the one that is expected */
		u n = mhead - mtail, p = in.mouse == 2 ? 4 : 3; if(n > MICE - 16) mtail += (n - (MICE - 16) + p - 1) / p * p;
		mouseByte(mice[mtail++ % MICE]);
	}
	while(tail != head) {
		if(head - tail > KEYS - 16) { tail = head - (KEYS - 16); up = ext = 0; }
		u v = ring[tail++ % KEYS]; if(v & 512) ++in.parity;
		v &= 255; ++in.keyBytes; in.lastKey[3] = in.lastKey[2]; in.lastKey[2] = in.lastKey[1]; in.lastKey[1] = in.lastKey[0]; in.lastKey[0] = v;
		if(v == 0xF0) up = 1; else if(v == 0xE0 || v == 0xE1) ext = 1; else { v |= up << 8 | ext << 9; up = ext = 0; return v; }
	}
	return 0;
}
u inputKey(void) {
	u key = 0, v; while((v = inputCode())) { u c = v & 255; if(!(v & 256) && c < sizeof(set2) && set2[c]) key = (u8)set2[c]; }
	for(u w = 0; w < 2; ++w) { u k = IO(0x28 + 4 * w), n = keys[w] & ~k; keys[w] = k; for(u i = 0; i < 32; ++i) if(n >> i & 1) { u bit = i + 32 * w, c = (u8)c64[(bit & 7) * 8 + (bit >> 3)]; if(c > 6) key = c; } }
	return key;
}
