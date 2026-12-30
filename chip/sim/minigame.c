/* A very small "game" for the simulation of step 3c: system calls, marks and output like the real one, so that the way "card, memory, start, result"
 * can be tried without 30 MB. Its place is 10000, like the real game's. CC0. */
typedef unsigned u;
#define MARK(n) __asm__ volatile("slti x0, x0, " #n)
static long call(long n, long a, long b, long c) { register long r7 __asm__("a7") = n, r0 __asm__("a0") = a, r1 __asm__("a1") = b, r2 __asm__("a2") = c; __asm__ volatile("ecall" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory"); return r0; }
u hwRun; static u big[4096] = {1, 2, 3}; static u heap;
void _start(void) {
	heap = call(214, 0, 0, 0);
	for(u i = 0; i < 6; ++i) {
		MARK(10); u h = i; for(u k = 0; k < 4096; ++k) h = h * 31 + (big[k] += i); static const char form[14] = "S 0 00000000\n"; char t[16]; for(int k = 0; k < 13; ++k) *(volatile char *)&t[k] = form[k]; t[2] += i; for(int k = 0; k < 8; ++k) t[4 + k] = "0123456789abcdef"[h >> (28 - 4 * k) & 15];
		if(hwRun != 1) t[0] = 'X'; if(i == 3) call(64, 1, (long)"no state line\n", 14); call(64, 1, (long)t, 13); if(i & 1) MARK(13);
	}
	call(93, 0, 0, 0); for(;;) ;
}
