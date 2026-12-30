/* A card test that only reads: the PC (sdprobe.py) sends a list of steps, this program does them on the card's line and writes down every answer.
 * It runs like the test kit (board/kit): loaded at 1000 by the boot program, same mailbox. It refuses every command that could write or erase. CC0. */
#include "../../soft/hw.h"
#define BOX ((vu *)0xFE00u)
#define ANS ((vu *)0xFE40u)
#define PAGE ((vu *)0xFF00u)
static void control(u v) { IO(0x48) = v; while(IO(0x48) & 1) ; }
static u byte(u v) { IO(0x44) = v; while(IO(0x48) & 1) ; return IO(0x40) & 255; }
static u crc7(u c, u v) { for(u i = 0; i < 8; ++i) { u x = (c >> 6 ^ v >> 7) & 1; c = (c << 1 & 127) ^ (x ? 9 : 0); v = v << 1 & 255; } return c; }
static u allowed(u n) { return n == 0 || n == 8 || n == 9 || n == 10 || n == 12 || n == 13 || n == 16 || n == 17 || n == 41 || n == 55 || n == 58 || n == 59; }
static u command(u n, u arg) {
	u c = 0, r; if(!allowed(n)) return 0xBAD; byte(255); c = crc7(c, 64 | n); byte(64 | n);
	for(int s = 24; s >= 0; s -= 8) { c = crc7(c, arg >> s & 255); byte(arg >> s & 255); }
	byte(c << 1 | 1); if(n == 12) byte(255);
	for(u i = 0; i < 10; ++i) if(!((r = byte(255)) & 128)) return r | i << 16;
	return 255;
}
static u data(u n, vu *to, u keep) { /* a block of n bytes: the first "keep" words of it are written down */
	u t = now(), v, c = 0, w = 0; while((v = byte(255)) == 255) if(now() - t > 300000) return 0x100;
	if(v != 0xFE) return 0x200 | v;
	for(u i = 0; i < n + 2; ++i) { v = byte(255); if(i < n && i / 4 < keep) { w = w >> 8 | v << 24; if((i & 3) == 3) to[i / 4] = w; } for(u k = 0; k < 8; ++k) { u x = (c >> 15 ^ v >> 7) & 1; c = (c << 1 & 0xFFFF) ^ (x ? 0x1021 : 0); v <<= 1; } }
	return c ? 0x300 : 0;
}
int main(void) {
	u seen = 0, life = 0; BOX[0] = 0; ANS[0] = 0; PAGE[2] = IO(0x58); PAGE[1] = 0x3154494B; IO(0x20) = 3;
	for(;;) {
		PAGE[3] = ++life; fence(); if(BOX[0] == seen) continue;
		const u n = BOX[0], cmd = BOX[1]; const vu *s = (const vu *)BOX[2]; const u steps = BOX[3]; vu *o = (vu *)BOX[4], *r = ANS + 1; r[13] = 0; r[0] = 0;
		if(cmd == 30) for(u i = 0; i < steps; ++i, s += 2, o += 8) { /* per step two words: what (with a number from bit 8 on), value; per answer eight */
			const u what = s[0] & 255, k = s[0] >> 8, v = s[1], t = now(); for(u j = 0; j < 8; ++j) o[j] = 0;
			if(what == 0) control(v);                                                            /* the line: divider and bit 8 = card selected */
			else if(what == 1) { u x = 255, y = 255; for(u j = 0; j < v; ++j) { x = byte(255); y &= x; } o[0] = x; o[2] = y; }  /* v times FF; last byte, all together */
			else if(what == 2) { u x = 0; o[0] = command(k & 63, v); for(u j = 0; j < k >> 8; ++j) x = x << 8 | byte(255); o[2] = x; } /* a command, then 0 to 4 bytes of its answer */
			else if(what == 3) { o[0] = command(k, 0); if((o[0] & 255) < 2) o[2] = data(16, o + 3, 4); else o[2] = 0x400; }  /* CSD (9) or CID (10) */
			else if(what == 4) while(now() - t < v) ;
			else if(what == 5) { u x, m = 0; do { command(55, 0); x = command(41, v); ++m; } while((x & 255) == 1 && now() - t < 2000000); o[0] = x; o[2] = m; } /* start until ready */
			else if(what == 6) { o[0] = command(17, v); if((o[0] & 255) == 0) o[2] = data(512, o + 3, 5); else o[2] = 0x400; } /* one block */
			else r[13] = 1;
			o[1] = now() - t; r[0] = i + 1;
		} else if(cmd != 1) r[13] = 1;
		r[14] = IO(0x10); seen = n; ANS[0] = n;
	}
}
