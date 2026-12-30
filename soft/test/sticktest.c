/* The joysticks of input.c on the PC: sticktest [SEED [ROUNDS]]. Random movements with short gaps, looked at every 2 ms by the timer's interrupt and now and then by the program,
 * against a plain reference: a line is released after 12 looks without it, a touch is never lost. CC0. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned T, raw, timer, sink;
static volatile unsigned *io(unsigned o);
#define IO(o) (*io(o))
#include INPUT
static volatile unsigned *io(unsigned o) { static volatile unsigned v; v = 0; if(o == 0x14) v = T; else if(o == 0x1C) { v = timer; timer = 0; } else if(o == 0x24) v = ~raw; else if(o == 0x28 || o == 0x2C) v = ~0u; else if(o == 0x34 || o == 0x38) v = 0; else return &sink; return &v; }
static unsigned rnd(unsigned n) { return (unsigned)rand() % n; }
int main(int argc, char **argv) {
	unsigned seed = argc > 1 ? atoi(argv[1]) : 1, rounds = argc > 2 ? atoi(argv[2]) : 100; long wrong = 0, looks = 0, asked = 0, gaps = 0, wrongGaps = 0; memset(&in, 0, sizeof(in));
	int left[32] = {0}, off[32], on[32] = {0}; unsigned touchedRef = 0; for(int i = 0; i < 32; ++i) off[i] = 99;
	for(unsigned r = 0; r < rounds; ++r) { srand(seed + r);
		for(int n = 0; n < 30000; ++n) { /* a minute */
			for(int i = 0; i < 32; ++i) if((0x7F7F7F7F >> i & 1) && --left[i] <= 0) { raw ^= 1u << i; left[i] = raw >> i & 1 ? 1 + rnd(rnd(3) ? 200 : 6) : 1 + rnd(rnd(3) ? 14 : 300); }
			unsigned longest = 0; for(int i = 0; i < 32; ++i) if(0x7F7F7F7F >> i & 1) { if(raw >> i & 1) { if(on[i] && off[i]) { unsigned g = off[i]; longest |= g; } on[i] = 1; off[i] = 0; } else if(on[i] && ++off[i] >= 12) on[i] = 0; }
			touchedRef |= raw; const unsigned before = in.gaps; timer = 8; inputArrived(); ++looks; T += 2000; if((longest != 0) != (in.gaps != before)) ++wrongGaps; gaps += longest != 0;
			if(!rnd(3)) { timer = 0; inputArrived(); } /* a byte of the keyboard in between: no look at the sticks */
			if(!rnd(12)) { unsigned want = touchedRef, got = inputSticks(); touchedRef = 0; for(int i = 0; i < 32; ++i) want |= (unsigned)on[i] << i; ++asked; if(got != want && ++wrong < 4) printf("round %u, look %d: %08x instead of %08x\n", r, n, got, want); } } }
	printf("%ld looks, asked %ld times, %ld gaps bridged (longest %u ms): %ld wrong answers, %ld gaps counted wrongly\n", looks, asked, gaps, in.gapMs, wrong, wrongGaps); return wrong || wrongGaps || in.gapMs != 22;
}
