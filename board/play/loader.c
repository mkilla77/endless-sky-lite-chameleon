/* The loader of the playable game (step 3d). The boot program brings it from the card (ESLITE.BIN), cardstart.S moves it to 1000, and there it stays: the
 * game jumps to it again when it needs a fresh copy of itself (a second pilot, or after a fault). It copies the finished game memory from
 * ESLITE/GAME.GAM (made by eslite/tools/mkgame.py) and continues it. What the game wants to keep lies below the log and is handed on in the letter box.
 * It only reads from the card. CC0. */
#include "../../soft/fat.h"
#include "../../soft/text.h"
#include "../../eslite/port/include/hwmap.h"
#define WHITE 0x7FFF
#define GREY 0x3DEF
#define BLUE 0x3EBF
#define YELLOW 0x7FE6
#define BOX ((vu *)HW_BOX)
void *memcpy(void *a, const void *b, __SIZE_TYPE__ n) { u8 *p = a; const u8 *q = b; while(n--) *p++ = *q++; return a; }
void *memset(void *a, int v, __SIZE_TYPE__ n) { u8 *p = a; while(n--) *p++ = v; return a; }
struct game { u magic, blocks, gp, a0, pc, heap, hwRun, total, fill_[8]; char title[64]; struct { u at, len, pos, sum; } b[8]; };
static union { struct game g; u room[128]; } h; static char line[128];
static u sum(u s, u a, u bytes) { for(const u *p = (const u *)a, *e = (const u *)(a + bytes); p < e; ++p) s = (s ^ *p) * 0x01000193u; return s; }
static void again(const char *what) { /* tell what is wrong and try again until it works: the card may just be missing */
	static u n; textLine(20, YELLOW, what); say(line, "TRYING AGAIN ... (%u)", ++n); textLine(22, GREY, line); u t = now(); while(now() - t < 1500000) ; sd.ready = 0;
}
static const char *load(u keep) {
	struct file f; u r = fatMount(); if(!r) r = fatFind("ESLITE/GAME.GAM", &f); if(!r) r = fatRead(&f, 0, &h, sizeof(h)); if(r) return r == FAT_NOTFOUND ? "THE FILE ESLITE/GAME.GAM IS MISSING ON THE CARD" : fatText(r);
	if(h.g.magic != HW_GAME || h.g.blocks > 8) return "GAME.GAM IS NOT A GAME FILE OF THIS VERSION";
	textLine(20, 0, ""); textLine(22, 0, ""); h.g.title[63] = 0; textLine(4, GREY, h.g.title); u done = 0, bar = 0; box(100, 204, 600, 16, 0); box(100, 200, 600, 2, GREY); box(100, 222, 600, 2, GREY);
	const u t0 = now(); for(u i = 0; i < h.g.blocks; ++i) {
		u s = 0x811C9DC5u, a = h.g.b[i].at, n = h.g.b[i].len, end = a + n; if((a | n) & 3 || a < 0x10000 || end > 0x2000000 || end < a || (a < HW_STACK && end > keep)) return "GAME.GAM IS DAMAGED (ADDRESSES)";
		for(u k = 0; k < n; ) { u m = n - k < 0x40000 ? n - k : 0x40000; if((r = fatRead(&f, h.g.b[i].pos + k, (void *)(a + k), m))) return fatText(r); s = sum(s, a + k, m); k += m; done += m; u x = (u)((u64)done * 600 / h.g.total); if(x > 600) x = 600; box(100 + bar, 204, x - bar, 16, BLUE); bar = x;
			say(line, "%f OF %f MB   %u %%   %u SECONDS     ", (u)((u64)done * 1000 >> 20), (u)((u64)h.g.total * 1000 >> 20), x / 6, (now() - t0) / 1000000); textAt(14, 8, WHITE, line); }
		if(s != h.g.b[i].sum) return "THE GAME WAS NOT READ CORRECTLY";
	}
	return 0;
}
int main(u how, u at, u bytes) {
	const u again_ = how == HW_KEEP; const char *e; while(IO(4) & 1) ; IO(0x20) = 1 | 2; textClear(HW_SCREEN0); IO(0x0C) = HW_SCREEN0;
	textAt(1, 0, BLUE, "ES-LITE FOR TURBO CHAMELEON 64"); say(line, "CORE %08x", IO(0x58)); textAt(1, 50, GREY, line); textAt(8, 8, WHITE, again_ ? "STEP 1 OF 2: READING THE UNIVERSE AGAIN FROM THE CARD" : "STEP 1 OF 2: READING THE GAME FROM THE CARD");
	textAt(30, 0, GREY, "BASED ON ENDLESS SKY 0.11.4 BY MICHAEL ZAHNISER AND MANY OTHERS"); textAt(31, 0, GREY, "GPL-3.0; PICTURES: SEE THE FILE COPYRIGHT ON THE CARD");
	while((e = load(again_ ? at : HW_LOG))) again(e);
	/* The game shows its first picture after some seconds: until then this stays on the screen. */
	textLine(8, WHITE, ""); textAt(8, 8, WHITE, "STEP 2 OF 2: STARTING THE GAME, ABOUT 3 SECONDS"); textLine(14, 0, "");
	BOX[1] = at; BOX[2] = bytes; BOX[0] = again_ ? HW_KEEP : 0; *(vu *)h.g.hwRun = 2; textClear(HW_SCREEN1); IO(0x20) = 1 | 2 | 8;
	register u a0 __asm__("a0") = h.g.a0; register u a1 __asm__("a1") = 1; register u t1 __asm__("t1") = h.g.gp; register u t2 __asm__("t2") = h.g.pc;
	__asm__ volatile("fence.i\n li t0, 0x6000\n csrs mstatus, t0\n csrw 0x003, x0\n mv gp, t1\n jr t2" :: "r"(a0), "r"(a1), "r"(t1), "r"(t2) : "t0"); __builtin_unreachable();
}
