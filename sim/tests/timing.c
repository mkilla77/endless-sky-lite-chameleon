/* What single operations cost on the simulated CPU. Each loop body runs REP times per pass,
 * between two marks; tests/timing.sh turns the marks into clocks per operation. */
#include <stdint.h>
#include <stdio.h>
#define STR2(x) #x
#define STR(x) STR2(x)
#define MARK(id) __asm__ volatile("slti x0, x0, " STR(id) : : : "memory")
#define PASSES 200
/* NAME: 16 copies of the body, 200 passes, warm caches (one pass before the mark). */
#define LOOP(ID, BODY, ...) \
	for(int w = 0; w < 2; ++w) { \
		if(w) MARK(ID); \
		for(int i = 0; i < (w ? PASSES : 1); ++i) \
			__asm__ volatile(".rept 16\n" BODY "\n.endr" __VA_ARGS__); \
		if(w) MARK(99); }
static uint8_t big[1 << 18] __attribute__((aligned(4096)));
static uint32_t ring[8] __attribute__((aligned(32)));
float fa = 1.0001f, fb = 0.9999f, fc = 1e-3f;
int main(void)
{
	float x = fa, y = fb, z = fc, r = 0;
	uint32_t a = 12345, b = 7, p = (uint32_t)ring, t = 0;
	ring[0] = p;
	LOOP(20, "nop")
	/* Independent operations: eight in a row, each with its own result register. */
#define OUT8 "=&f"(r8[0]), "=&f"(r8[1]), "=&f"(r8[2]), "=&f"(r8[3]), "=&f"(r8[4]), "=&f"(r8[5]), "=&f"(r8[6]), "=&f"(r8[7])
#define EIGHT(OP, ARGS) OP " %0" ARGS "\n" OP " %1" ARGS "\n" OP " %2" ARGS "\n" OP " %3" ARGS "\n" OP " %4" ARGS "\n" OP " %5" ARGS "\n" OP " %6" ARGS "\n" OP " %7" ARGS
	float r8[8];
	LOOP(40, EIGHT("fadd.s", ", %8, %9"), : OUT8 : "f"(x), "f"(z))
	LOOP(41, EIGHT("fmul.s", ", %8, %9"), : OUT8 : "f"(x), "f"(y))
	LOOP(42, EIGHT("fmadd.s", ", %8, %9, %9"), : OUT8 : "f"(x), "f"(y))
	LOOP(43, EIGHT("flw", ", 0(%8)"), : OUT8 : "r"(&fa))
	LOOP(44, "fsw %0, 0(%1)", : : "f"(x), "r"(ring + 4))
	LOOP(45, "fmv.x.w %0, %1", : "=&r"(t) : "f"(x))
	r += r8[0] + r8[7];
	LOOP(21, "add %0, %0, %1", : "+r"(a) : "r"(b))
	LOOP(22, "mul %0, %0, %1", : "+r"(a) : "r"(b))
	LOOP(23, "divu %0, %1, %2", : "=&r"(t) : "r"(a), "r"(b))
	LOOP(24, "lw %0, 0(%0)", : "+r"(p))
	LOOP(25, "lw %0, 0(%1)", : "=&r"(t) : "r"(ring))
	LOOP(26, "fadd.s %0, %0, %1", : "+f"(x) : "f"(z))
	LOOP(27, "fadd.s %0, %1, %2", : "=&f"(r) : "f"(x), "f"(z))
	LOOP(28, "fmul.s %0, %0, %1", : "+f"(x) : "f"(y))
	LOOP(29, "fmadd.s %0, %0, %1, %2", : "+f"(x) : "f"(y), "f"(z))
	LOOP(30, "fdiv.s %0, %1, %2", : "=&f"(r) : "f"(x), "f"(y))
	LOOP(31, "fsqrt.s %0, %1", : "=&f"(r) : "f"(y))
	LOOP(32, "flw %0, 0(%1)\nfadd.s %0, %0, %0", : "=&f"(r) : "r"(&fa))
	LOOP(33, "flt.s %0, %1, %2", : "=&r"(t) : "f"(x), "f"(y))
	LOOP(34, "flt.s %0, %1, %2\nbeqz %0, 1f\n1:", : "=&r"(t) : "f"(x), "f"(y))
	LOOP(35, "fcvt.s.w %0, %1", : "=&f"(r) : "r"(b))
	LOOP(36, "fcvt.w.s %0, %1", : "=&r"(t) : "f"(x))
	LOOP(37, "j 1f\n1:")
	LOOP(38, "beqz x0, 1f\nnop\n1:")
	LOOP(39, "sw %0, 0(%1)", : : "r"(b), "r"(ring))
	/* Memory: one pass over 256 KB, 32 bytes apart (every load misses), then stores. */
	MARK(50);
	for(uint8_t *q = big; q < big + sizeof(big); q += 128)
		__asm__ volatile("lw %0, 0(%1)\nlw %0, 32(%1)\nlw %0, 64(%1)\nlw %0, 96(%1)" : "=&r"(t) : "r"(q));
	MARK(99);
	MARK(51);
	for(uint8_t *q = big; q < big + (1 << 16); q += 16)
		__asm__ volatile("sw %0, 0(%1)\nsw %0, 4(%1)\nsw %0, 8(%1)\nsw %0, 12(%1)" : : "r"(b), "r"(q));
	MARK(99);
	MARK(52);
	for(uint8_t *q = big; q < big + (1 << 18); q += 256)
		__asm__ volatile("sw %0, 0(%1)\nsw %0, 64(%1)\nsw %0, 128(%1)\nsw %0, 192(%1)" : : "r"(b), "r"(q));
	MARK(99);
	printf("%g %g %u %u\n", x, r, a, t);
	return 0;
}
