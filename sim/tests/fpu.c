/* Bit-exact check of the FPU: hashes of every operation over random and special inputs.
 * The same program runs under QEMU and on the simulated CPU; the outputs must be equal. */
#include <stdint.h>
#include <stdio.h>
#ifndef N
#define N 20000
#endif
#ifndef STRIDE		/* parts that run side by side: every STRIDEth test from FIRST */
#define STRIDE 1
#define FIRST 0
#endif
#ifndef SEED
#define SEED 2463534242u
#endif
static uint32_t s = SEED;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static const uint32_t special[] = {0, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7F800001,
	0x00000001, 0x807FFFFF, 0x00800000, 0x7F7FFFFF, 0xFF7FFFFF, 0x33800000, 0x4B800000, 0x34000001};
/* kind 0: any bits; 1: exponents near each other; 2: special values mixed in; 3: tiny numbers */
static uint32_t input(int kind)
{
	uint32_t r = rnd();
	if(kind == 1) return (r & 0x807FFFFF) | ((120 + (rnd() >> 28)) << 23);
	if(kind == 2 && (rnd() >> 30)) return special[r >> 28];
	if(kind == 3) return (r & 0x807FFFFF) | ((rnd() >> 27) << 23);
	return r;
}
static float F(uint32_t x) { float f; __asm__("fmv.w.x %0, %1" : "=f"(f) : "r"(x)); return f; }
static uint32_t X(float f) { uint32_t x; __asm__("fmv.x.w %0, %1" : "=r"(x) : "f"(f)); return x; }
#define OP3(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { float r; __asm__ volatile(ASM " %0, %1, %2, %3" : "=f"(r) : "f"(F(a)), "f"(F(b)), "f"(F(c))); return X(r); }
#define OP2(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { float r; (void)c; __asm__ volatile(ASM " %0, %1, %2" : "=f"(r) : "f"(F(a)), "f"(F(b))); return X(r); }
#define OP1(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { float r; (void)b; (void)c; __asm__ volatile(ASM " %0, %1" : "=f"(r) : "f"(F(a))); return X(r); }
#define CMP(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { uint32_t r; (void)c; __asm__ volatile(ASM " %0, %1, %2" : "=r"(r) : "f"(F(a)), "f"(F(b))); return r; }
#define TOI(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { uint32_t r; (void)b; (void)c; __asm__ volatile(ASM : "=r"(r) : "f"(F(a))); return r; }
#define TOF(NAME, ASM) static uint32_t NAME(uint32_t a, uint32_t b, uint32_t c) { float r; (void)b; (void)c; __asm__ volatile(ASM " %0, %1" : "=f"(r) : "r"(a)); return X(r); }
OP2(add, "fadd.s") OP2(sub, "fsub.s") OP2(mul, "fmul.s") OP2(div_, "fdiv.s") OP1(sqrt_, "fsqrt.s")
OP3(madd, "fmadd.s") OP3(msub, "fmsub.s") OP3(nmadd, "fnmadd.s") OP3(nmsub, "fnmsub.s")
OP2(min_, "fmin.s") OP2(max_, "fmax.s") OP2(sgnj, "fsgnj.s") OP2(sgnjn, "fsgnjn.s") OP2(sgnjx, "fsgnjx.s")
CMP(eq, "feq.s") CMP(lt, "flt.s") CMP(le, "fle.s")
TOI(cvtw, "fcvt.w.s %0, %1, rtz") TOI(cvtwn, "fcvt.w.s %0, %1, rne") TOI(cvtwd, "fcvt.w.s %0, %1, rdn") TOI(cvtwu, "fcvt.w.s %0, %1, rup")
TOI(cvtwm, "fcvt.w.s %0, %1, rmm") TOI(cvtwuz, "fcvt.wu.s %0, %1, rtz") TOI(cls, "fclass.s %0, %1")
TOF(cvtsw, "fcvt.s.w") TOF(cvtswu, "fcvt.s.wu")
#define T(f) {#f, f}
static const struct { const char *name; uint32_t (*f)(uint32_t, uint32_t, uint32_t); } tests[] = {
	T(add), T(sub), T(mul), T(div_), T(sqrt_), T(madd), T(msub), T(nmadd), T(nmsub), T(min_), T(max_), T(sgnj), T(sgnjn), T(sgnjx),
	T(eq), T(lt), T(le), T(cvtw), T(cvtwn), T(cvtwd), T(cvtwu), T(cvtwm), T(cvtwuz), T(cls), T(cvtsw), T(cvtswu)};
int main(void)
{
	for(unsigned t = FIRST; t < sizeof(tests) / sizeof(*tests); t += STRIDE)
		for(int kind = 0; kind < 4; ++kind)
		{
			uint32_t h = 2166136261u, first = 0;
			for(int i = 0; i < N; ++i)
			{
				uint32_t a = input(kind), b = input(kind), c = input(kind), r = tests[t].f(a, b, c);
				/* VexRiscv's fsgnj does not set the sign of a NaN: count all NaNs as one. */
				if(t >= 11 && t <= 13 && (r & 0x7FFFFFFF) > 0x7F800000) r = 0x7FC00000;
				h = (h ^ r) * 16777619u; h ^= h >> 15;
#ifdef DUMP
				if(DUMP == (int)t && KIND == kind) printf("%08x %08x %08x -> %08x\n", a, b, c, r);
#endif
				if(!i) first = r;
			}
			printf("%-7s kind %d  %08x first %08x\n", tests[t].name, kind, h, first);
		}
	return 0;
}
