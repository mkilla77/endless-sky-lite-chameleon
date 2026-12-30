/* input.c on the PC: inputtest [SEED [ROUNDS]]. A keyboard and a mouse send bytes at the speed of real ones while the program looks at them only now and then, with
 * pauses as for saving and loading. No key may be lost (a lost release is a key that stays down), and the mouse must never show a button that was not pressed. CC0. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned T, latch[2], sink; static volatile unsigned *io(unsigned o);
#define IO(o) (*io(o))
#include INPUT
static volatile unsigned *io(unsigned o) { static volatile unsigned v; v = 0; if(o == 0x14) v = T; else if(o == 0x34 || o == 0x38) { v = latch[o == 0x38]; latch[o == 0x38] = 0; } else if(o == 0x24 || o == 0x28 || o == 0x2C) v = ~0u; else if(o == 0x1C) v = 0; else return &sink; return &v; }
struct sent { unsigned t; int v; }; static struct sent q[2][1 << 20]; static unsigned qn[2], qi[2]; static unsigned rnd(unsigned n) { return (unsigned)rand() % n; }
static void put(int d, unsigned *t, int v) { q[d][qn[d]++] = (struct sent){*t, v}; *t += 900 + rnd(500); }
int main(int argc, char **argv) {
	unsigned seed = argc > 1 ? atoi(argv[1]) : 1, rounds = argc > 2 ? atoi(argv[2]) : 200; long keysLost = 0, falseButtons = 0, wrongPlace = 0, codes = 0, packets = 0;
	static struct { unsigned t; int code; } key[1 << 18]; static struct { unsigned t; int b, dx, dy, w; } pk[1 << 18];
	for(unsigned r = 0; r < rounds; ++r) {
		srand(seed + r); const int wheel = r & 1, most = r % 4 < 2 ? 3000000 : 15000000; const unsigned p = wheel ? 4 : 3, end = 60000000; unsigned nk = 0, np = 0, t; memset(&in, 0, sizeof(in)); in.mouse = wheel ? 2 : 1; in.x = 400; in.y = 300; qn[0] = qn[1] = qi[0] = qi[1] = 0; latch[0] = latch[1] = 0; T = 1000 + rand(); const unsigned T0 = T;
		while(inputCode()) ; up = ext = mn = 0; /* nothing may be left from the round before, which can have ended in the middle of a key's bytes */
		/* the keyboard: keys go down and up, a held one repeats; up to 25 bytes a second, so 496 of them last for 19 s; the pauses go up to 15 */
		for(t = T0 + 5000; t - T0 < end; ) { static const int K[] = {0x76, 0x4B, 0x23, 0x174, 0x16B, 0x29, 0x5A}; int k = K[rnd(7)], n = rnd(4) ? 1 : 1 + rnd(12); while(n--) { if(k & 256) put(0, &t, 0xE0); put(0, &t, k & 255); key[nk].t = t; key[nk++].code = (k & 255) | (k & 256 ? 512 : 0); t += 100000; }
			if(k & 256) put(0, &t, 0xE0); put(0, &t, 0xF0); put(0, &t, k & 255); key[nk].t = t; key[nk++].code = (k & 255) | 256 | (k & 256 ? 512 : 0); t += 100000 + rnd(400000); }
		/* the mouse: 80 packets a second while the hand moves, then a rest */
		for(t = T0 + 7000; t - T0 < end; ) { int b = 0; for(unsigned n = 20 + rnd(400); n--; ) { if(!rnd(25)) b = rnd(2) ? 1 << rnd(3) : 0; int dx = (int)rnd(21) - 10, dy = (int)rnd(21) - 10, w = wheel && !rnd(9) ? (int)rnd(3) - 1 : 0; unsigned s = t;
				put(1, &t, 8 | b | (dx < 0) << 4 | (dy < 0) << 5); put(1, &t, dx & 255); put(1, &t, dy & 255); if(wheel) put(1, &t, w & 255); pk[np].t = t; pk[np].b = b; pk[np].dx = dx; pk[np].dy = dy; pk[np++].w = w; t = s + 12500; }
			t += rnd(3000000); }
		/* the program: every 33 ms, now and then a pause */
		unsigned ik = 0, ip = 0; int x = 400, y = 300, w = 0, b = 0, lostSome = 0;
		while(T - T0 < end) {
			const unsigned was = T, stop = T + (rnd(30) ? 20000 + rnd(30000) : 200000 + rnd(most)); /* the interrupts until then, each at its own time */
			for(;;) { int d = -1; for(int i = 0; i < 2; ++i) if(qi[i] < qn[i] && (int)(q[i][qi[i]].t - stop) <= 0 && (d < 0 || (int)(q[i][qi[i]].t - q[d][qi[d]].t) < 0)) d = i; if(d < 0) break; T = q[d][qi[d]].t; latch[d] = q[d][qi[d]++].v | 256; inputArrived(); }
			T = stop; unsigned before = ip; while(ip < np && (int)(pk[ip].t - T) < 0) ++ip;
			/* the bytes in the queue have the time of their beginning; count only packets whose last byte is there */
			unsigned whole = qi[1] / p; if(ip > whole) ip = whole; if(ip < whole) ip = whole; if((ip - before) * p > 900) lostSome = 1;
			for(unsigned i = before; i < ip; ++i) { b = pk[i].b; x += pk[i].dx; y -= pk[i].dy; w -= pk[i].w; x = x < 0 ? 0 : x > 799 ? 799 : x; y = y < 0 ? 0 : y > 599 ? 599 : y; } packets += ip - before;
			for(u c; (c = inputCode()); ++codes) { if(ik < nk && (int)c == key[ik].code) ++ik; else { if(++keysLost < 4) printf("round %u at %.3f s: code %03x instead of %03x, %u waited, last look %.3f s before\n", r, (T - T0) / 1e6, c, ik < nk ? key[ik].code : 0, (unsigned)(head - tail), (T - was) / 1e6); for(unsigned j = ik; j < nk && j < ik + 600; ++j) if(key[j].code == (int)c) { ik = j + 1; break; } } }
			if(in.buttons != (u)b) ++falseButtons;
			if(!lostSome && (in.x != x || in.y != y || in.wheel != w)) { ++wrongPlace; x = in.x; y = in.y; w = in.wheel; } else if(lostSome) { x = in.x; y = in.y; w = in.wheel; lostSome = 0; }
		}
		T += 1 << 20;
	}
	printf("%u rounds of a minute, %ld key codes, %ld packets of the mouse: %ld times keys lost, %ld times a wrong button, %ld times a wrong place\n", rounds, codes, packets, keysLost, falseButtons, wrongPlace); return keysLost || falseButtons || wrongPlace;
}
