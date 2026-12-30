/* The test kit: one small program that stays in memory (below 10000) while the PC tool (board/es.py) uses the board. The tool sends it over USB, the
 * boot program starts it. The PC writes a command into the mailbox, the kit answers there. It also carries the game: it unpacks its memory image,
 * starts it, answers its system calls and keeps the results. CC0.
 *
 * Mailbox (page FE00): 00 number of the command, written last; 04 command; 08-24 values. Answer: 40 number again, written last; 44-7C values.
 * FF0C counts up while the kit waits (sign of life), FF04 = "KIT1". Started from the SD card (a0 = "CARD") it also shows its menu (menu.c). */
#include "kit.h"
#define BOX ((vu *)0xFE00u)
#define ANS ((vu *)0xFE40u)
#define PAGE ((vu *)0xFF00u)
static inline void fencei(void) { __asm__ volatile("fence.i"); }
void *memcpy(void *a, const void *b, __SIZE_TYPE__ n) { u8 *p = a; const u8 *q = b; while(n--) *p++ = *q++; return a; }
void *memset(void *a, int v, __SIZE_TYPE__ n) { u8 *p = a; while(n--) *p++ = v; return a; }
static u led; static void lights(u green, u red) { led = 1 | green << 1 | red << 2; IO(0x20) = led; }

/* ---- memory test. Everything it needs while the memory may be unreliable is in registers and in the code cache: the loops are run once before. */
static inline u pattern(u kind, u seed, u a) {
	switch(kind) {
	case 0: return a ^ seed;                                       /* the address: finds wrong or missing address lines */
	case 1: return ~(a ^ seed);
	case 2: return (a >> 2 & 1 ? 0xAAAA5555u : 0x5555AAAAu) ^ seed; /* every data line changes with every word */
	case 3: return a >> 2 & 1 ? 0u : ~0u;                          /* all lines together */
	case 4: return 0x00010001u << (a >> 2 & 15);                   /* one line at a time */
	default: { u x = a * 0x9E3779B1u ^ seed; x ^= x >> 15; x *= 0x85EBCA77u; return x ^ x >> 13; } /* noise */
	}
}
__attribute__((noinline)) void fill(u from, u to, u kind, u seed) { for(u a = from; a < to; a += 4) *(vu *)a = pattern(kind, seed, a); }
__attribute__((noinline)) void compare(u from, u to, u kind, u seed, struct found *f) {
	u errors = f->errors, addr = f->addr, got = f->got, want = f->want, bits = f->bits;
	for(u a = from; a < to; a += 4) { u g = *(vu *)a, w = pattern(kind, seed, a); if(g != w) { if(!errors++) { addr = a; got = g; want = w; } bits |= g ^ w; } }
	f->errors = errors; f->addr = addr; f->got = got; f->want = want; f->bits = bits;
}

/* ---- the clock of the SDRAM chip */
static int position(void) { return (int)(signed char)IO(0x50); }
static inline void steps(u n, u later, vu *reg) { while(n--) { *reg = 1 | later << 1; while(IO(0x50) >> 8 & 1) ; } }
static void moveTo(int to) { int n = to - position(); if(n > 0) steps(n, 1, &IO(0x50)); else steps(-n, 0, &IO(0x50)); }
/* One position of the window (start.S, by hand, because nothing may touch the stack while the memory is unreliable): takes n steps, writes and
 * compares [from, end) with noise and with all lines changing, comes back, only then stores errors, wrong bits and the last wrong address. */
extern void window(u n, u later, u from, u end, u rounds, vu *res);

/* ---- checksums. The same as board/es.py and chip/sim/refsums.cpp */
u sum(u a, u bytes, u mask) { u h = 0x811C9DC5u; for(const u *p = (const u *)a, *e = (const u *)(a + bytes); p < e; ++p) h = (h ^ (*p & mask)) * 0x01000193u; return h; }

/* ---- unpacking (deflate, RFC 1951) */
static u inA, inEnd, hold, bits, broken;
static u take(u n) { while(bits < n) { if(inA >= inEnd) { broken = 1; return 0; } hold |= (u)*(u8 *)inA++ << bits; bits += 8; } u v = hold & ((1u << n) - 1); hold >>= n; bits -= n; return v; }
struct code { u16 count[16], symbol[288]; }; static struct code lengths, distances;
static void build(struct code *c, const u8 *len, u n) {
	u16 at[16]; for(u i = 0; i < 16; ++i) c->count[i] = 0; for(u i = 0; i < n; ++i) ++c->count[len[i]]; c->count[0] = 0; at[1] = 0;
	for(u i = 1; i < 15; ++i) at[i + 1] = at[i] + c->count[i];
	for(u i = 0; i < n; ++i) if(len[i]) c->symbol[at[len[i]]++] = i;
}
static u symbol(const struct code *c) {
	int code = 0, first = 0, index = 0;
	for(u i = 1; i < 16; ++i) { if(!bits) { if(inA >= inEnd) { broken = 1; return 256; } hold = *(u8 *)inA++; bits = 8; } code |= hold & 1; hold >>= 1; --bits; int n = c->count[i]; if(code - n < first) return c->symbol[index + code - first]; index += n; first = (first + n) << 1; code <<= 1; }
	broken = 2; return 256;
}
static u inflate(u from, u len, u to, u room) { /* returns the bytes made; broken != 0: wrong data */
	static const u16 lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
	static const u8 lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0}, dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13}, order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
	static u8 len_[320]; u out = to, last; const u end = to + room; inA = from; inEnd = from + len; hold = bits = broken = 0;
	do {
		last = take(1); u type = take(2);
		if(type == 0) { hold = bits = 0; u n = *(u8 *)inA | *(u8 *)(inA + 1) << 8; inA += 4; if(inA + n > inEnd || out + n > end) { broken = 3; break; } while(n--) *(u8 *)out++ = *(u8 *)inA++; continue; }
		if(type == 3) { broken = 4; break; }
		if(type == 1) { u i = 0; for(; i < 144; ++i) len_[i] = 8; for(; i < 256; ++i) len_[i] = 9; for(; i < 280; ++i) len_[i] = 7; for(; i < 288; ++i) len_[i] = 8; build(&lengths, len_, 288); for(i = 0; i < 30; ++i) len_[i] = 5; build(&distances, len_, 30); }
		else {
			u nl = take(5) + 257, nd = take(5) + 1, nc = take(4) + 4, i; for(i = 0; i < 19; ++i) len_[order[i]] = i < nc ? take(3) : 0;
			build(&lengths, len_, 19);
			for(i = 0; i < nl + nd && !broken; ) { u s = symbol(&lengths); if(s < 16) len_[i++] = s; else { u v = 0, n; if(s == 16) { v = i ? len_[i - 1] : 0; n = 3 + take(2); } else if(s == 17) n = 3 + take(3); else n = 11 + take(7); while(n-- && i < 320) len_[i++] = v; } }
			build(&distances, len_ + nl, nd); build(&lengths, len_, nl);
		}
		while(!broken) {
			u s = symbol(&lengths); if(s == 256) break;
			if(s < 256) { if(out >= end) { broken = 5; break; } *(u8 *)out++ = s; continue; }
			s -= 257; if(s > 28) { broken = 6; break; } u n = lbase[s] + take(lext[s]), d = symbol(&distances); if(d > 29) { broken = 7; break; } d = dbase[d] + take(dext[d]);
			if(d > out - to || out + n > end) { broken = 8; break; } while(n--) { *(u8 *)out = *(u8 *)(out - d); ++out; }
		}
	} while(!last && !broken);
	return out - to;
}

/* ---- the game: its system calls, and the marks in its code that the PC tool has turned into traps */
struct run g;
extern void enter(u gp, u sp, u a0, u a1, u pc); extern void trapEntry(void); extern u leaveSp;
static u64 microseconds(void) { u t = IO(0x14); if(t < g.usLast) ++g.usHigh; g.usLast = t; return (u64)g.usHigh << 32 | t; }
static void leave(u code) { g.exited = 1; g.code = code; __asm__ volatile("la t0, leaveSp\n lw sp, 0(t0)\n j leaveHere"); __builtin_unreachable(); }
static void picture(void) { /* checksum of the picture that was drawn last, once per picture (slow: only when asked for) */
	u fb = IO(0x08); if(fb == g.lastFb || !fb) return;
	while(IO(0x04) & 1) ;
	fence(); g.lastFb = fb; if(g.sumN < 1024) ((vu *)(LOGS + OUTSIZE))[g.sumN++] = sum(fb, 960000, 0x7FFF7FFFu);
}
void trap(u *r, u cause, u pc) { /* r: a0-a7 as saved by trapEntry */
	u id = 0; for(vu *t = (vu *)(LOGS + OUTSIZE + 0x1000); *t; t += 2) if(t[0] == pc) { id = t[1]; break; }
	if(cause == 11 && id) { /* a mark: its address is in the table from the PC */
		if(g.markN < 3500) { vu *m = (vu *)(LOGS + OUTSIZE + 0x2000 + 16 * g.markN++); m[0] = id; m[1] = IO(0x18); m[2] = IO(0x10); m[3] = IO(0x04); }
		if(g.check && (id == 10 || id == 9)) picture();
		return;
	}
	if(cause != 11) { g.bad = cause | 0x100; g.badCall = pc; leave(0xDEAD); }
	switch(r[7]) {
	case 64: { const u8 *s = (const u8 *)r[1]; for(u i = 0; i < r[2] && g.outN < OUTSIZE; ++i) *(u8 *)(LOGS + g.outN++) = s[i]; r[0] = r[2]; break; }
	case 214: if(r[0] && r[0] <= LOGS) g.brk = r[0]; r[0] = g.brk; break;
	case 403: { u64 t = microseconds(); u s = 0; while(t >= 1000000) { t -= 1000000; ++s; } vu *p = (vu *)r[1]; p[0] = s; p[1] = 0; p[2] = (u)t * 1000; p[3] = 0; r[0] = 0; break; }
	case 57: r[0] = 0; break;
	case 291: r[0] = (u)-2; break;
	case 93: case 94: leave(r[0]); break;
	case 172: case 129: g.bad = r[7]; leave(0xABAD); break;
	default: g.bad = r[7]; g.badCall = pc; r[0] = (u)-38;
	}
}

void play(u gp, u sp, u a0, u pc, u check, u heap, u hwRun) { /* runs the game until it ends; results in g and LOGS */
	for(u *p = (u *)&g; p < (u *)(&g + 1); ++p) *p = 0; while(IO(4) & 1) ;
	IO(8) = 0; g.brk = heap; g.check = check; *(vu *)hwRun = 1; fencei(); PAGE[1] = 0x454D4147; /* "GAME" */
	__asm__ volatile("la t0, trapEntry\n csrw mtvec, t0\n li t0, 0x6000\n csrs mstatus, t0\n csrw 0x003, x0" ::: "t0"); g.start = IO(0x18); enter(gp, sp, a0, 1, pc);
	PAGE[1] = 0x3154494B;
}

static u listTo, listEnd; static u name(void *w, const char *n, const struct file *f) { (void)w; u8 *p = (u8 *)listTo, *e = (u8 *)listEnd; if(e - p < 300) return 1; p = (u8 *)say((char *)p, "%u %u %s\n", f->dir, f->size, n); listTo = (u)p; return 0; }

int main(u how) {
	u seen = 0, life = 0, menu = how == 0x44524143, listens = 0; /* 2: the input command was the last one, 1: it was used before */ BOX[0] = 0; ANS[0] = 0; PAGE[2] = IO(0x58); PAGE[1] = 0x3154494B; lights(1, 0); if(menu) menuStart();
	for(;;) {
		PAGE[3] = ++life; lights(IO(0x14) >> 17 & 1, 0); fence();
		if(BOX[0] == seen) { if(menu) menuTick(); continue; }
		if(menu || listens) inputStop(); if(listens) listens = 1; /* nothing may disturb a command from the PC */
		const u n = BOX[0], cmd = BOX[1], a = BOX[2], b = BOX[3], c = BOX[4], d = BOX[5], e = BOX[6]; vu *r = ANS + 1; const u t0 = IO(0x18); u t1; lights(1, 0); r[13] = 0;
		switch(cmd) {
		case 1: r[0] = n; break;
		case 2: { /* checksum of b blocks of c bytes from a on, results to d */ for(u i = 0; i < b; ++i) ((vu *)d)[i] = sum(a + i * c, c, ~0u); break; }
		case 3: { /* unpack b bytes from a on; e: checksum of the result. What comes out: words "target, length", then the data, until target 0 */
			r[0] = inflate(a, b, c, d); r[1] = broken; r[2] = 0; if(broken) break; r[2] = sum(c, (r[0] + 3) & ~3u, ~0u); if(r[2] != e) { r[1] = 99; break; }
			for(u *p = (u *)c; p[0] || p[1]; ) { u *to = (u *)p[0], w = p[1] / 4; p += 2; while(w--) *to++ = *p++; } fencei(); break; }
		case 4: fill(a, b, c, d); break;
		case 5: { struct found f = {0, 0, 0, 0, 0}; fence(); compare(a, b, c, d, &f); r[0] = f.errors; r[1] = f.addr; r[2] = f.got; r[3] = f.want; r[4] = f.bits; break; }
		case 6: if((int)a >= -12 && (int)a <= 12) moveTo((int)a); r[0] = (u)position(); break;
		case 7: { int n = (int)a - position(); if(n >= -12 && n <= 12) window(n < 0 ? -n : n, n > 0, b, c, d, r); else r[13] = 1; r[3] = (u)position(); break; }
		case 8: { /* the blitter draws the list a into the picture b (c: and shows it); time in microseconds */
			while(IO(4) & 1) ; IO(8) = b; IO(4) = a; t1 = IO(0x18); while(IO(4) & 1) if(IO(0x18) - t1 > 200000000u) { r[1] = 1; break; } r[0] = IO(0x18) - t1; if(c) IO(0xC) = b; fence(); r[2] = sum(b, 960000, 0x7FFF7FFFu); break; }
		case 9: { /* the game: a gp, b sp, c a0, d pc, e bit 0: checksums of the pictures; BOX[7]: end of its heap; BOX[8]: address of hwRun */
			play(a, b, c, d, e & 1, BOX[7], BOX[8]); r[0] = g.code; r[1] = g.outN; r[2] = g.markN; r[3] = g.sumN; r[4] = g.bad; r[5] = g.badCall; r[6] = g.start; r[7] = g.brk; break; }
		case 10: { u (*f)(u, u) = (u (*)(u, u))a; fencei(); r[0] = f(b, c); break; } /* another program (CoreMark) as a function */
		case 11: { /* endurance: a rounds over [b, c) while the blitter draws the list d again and again into the second screen */
			struct found f = {0, 0, 0, 0, 0}; u k; for(k = 0; k < a; ++k) { if(d && !(IO(4) & 1)) { IO(8) = SCREEN2; IO(4) = d; } fill(b, c, k % 6, e + k * 0x1234567); if(d && !(IO(4) & 1)) { IO(8) = SCREEN2; IO(4) = d; } fence(); compare(b, c, k % 6, e + k * 0x1234567, &f); PAGE[3] = ++life; PAGE[4] = f.errors; }
			while(IO(4) & 1) ; r[0] = f.errors; r[1] = f.addr; r[2] = f.got; r[3] = f.want; r[4] = f.bits; r[5] = k; break; }
		case 12: IO(0xC) = a; r[0] = IO(0x10); break;
		case 13: { /* SD card: a: divider and early bit; b: start the card again. Then the file system */
			sdDivider = a ? a : 1; if(b || !sd.ready) sd.ready = 0; r[0] = fatMount(); r[1] = sd.sectors; r[2] = sd.high; r[3] = fat.per; r[4] = fat.clusters; r[5] = fat.start; r[6] = (u)sd.cid; r[7] = sd.retries; r[8] = sd.lastError; r[9] = sd.worst; r[10] = sd.ready; break; }
		case 14: { static struct file f; r[0] = fatFind((const char *)a, &f); r[1] = f.size; r[2] = f.dir; r[3] = f.first; if(!r[0] && c) { t1 = now(); r[0] = fatRead(&f, b, (void *)d, c); r[4] = now() - t1; r[5] = r[0] ? 0 : sum(d, (c + 3) & ~3u, ~0u); } r[7] = sd.retries; break; } /* file a: c bytes from b on to d */
		case 15: { u n = sd.retries; t1 = now(); r[0] = sdRead(a, (void *)c, b); r[1] = now() - t1; r[2] = sd.retries - n; r[3] = sd.worst; r[4] = r[0] ? 0 : sum(c, b * 512, ~0u); break; } /* sectors a .. a + b - 1 to c */
		case 16: r[0] = background(a, b, c, d, r + 1); break;
		case 17: { static struct file f; r[0] = fatFind((const char *)a, &f); listTo = b; listEnd = b + c; *(vu *)b = 0; if(!r[0]) r[0] = fatList(&f, name, 0); r[1] = listTo - b; break; } /* directory a as text to b */
		case 18: /* input devices; a = 1: look for the mouse again */ if(a || !listens) inputStart(); else inputResume(); listens = 2; for(t1 = now(); now() - t1 < b; ) inputKey(); for(u i = 0; i < 7; ++i) r[i] = i < 1 ? IO(0x24) : i < 2 ? IO(0x28) : i < 3 ? IO(0x2C) : i < 4 ? IO(0x30) : i < 5 ? in.keyBytes << 16 | in.packets : i < 6 ? (u)in.y << 16 | in.x : in.buttons | in.mouse << 8 | in.parity << 16; r[7] = in.lastKey[0]; r[8] = in.wheel; r[9] = in.bytes; break;
		case 19: { static struct sound s; if(a == 0) sndSine(b, &s, c); else if(a == 1) sndPlay(b, &s, c, d & 0xFFFF, d >> 16); else if(a == 2) sndStop(b); else if(a == 3) r[0] = sndWav((const char *)b, c, d, &s); r[1] = s.at; r[2] = s.bytes; r[3] = s.rate; r[4] = s.loop; r[5] = sndPlaying(); break; }
		case 20: menu = a; if(a) menuStart(); else inputStop(); break;
		case 21: if(!menu) menuStart(); menu = 1; hurry = b ? b : 1000; r[0] = menuDo('0' + a); r[1] = (u)results; r[2] = COLS + 2; break; /* a point of the menu */
		default: r[13] = 1;
		}
		r[12] = IO(0x18) - t0; r[14] = IO(0x10); seen = n; ANS[0] = n; if(menu || listens == 2) inputResume();
	}
}
