/* ES-lite float port (Stage 1b), CC0: 64-bit integer <-> float conversions for an FPU
 * without double (rv32imf). libgcc's versions go through software double
 * (__muldf3 and others); these use the 32-bit conversion instructions and give
 * the same, correctly rounded results. They replace libgcc's at link time.
 * Only built into the single-precision variants (__riscv_flen == 32).
 */
#if defined(__riscv_flen) && __riscv_flen == 32

#include <stdint.h>

static float Pow2(int n)
{
	union { uint32_t i; float f; } u = { (uint32_t)(127 + n) << 23 };
	return u.f;
}

/* Rounds a value of up to 64 bits to float: shift it into 32 bits, keeping a
 * sticky bit for the dropped part, convert, scale back. */
static float FromU64(uint64_t u)
{
	uint32_t hi = (uint32_t)(u >> 32);
	if(!hi)
		return (float)(uint32_t)u;
	int shift = 32 - __builtin_clz(hi);
	uint32_t low = (uint32_t)(u >> shift) | ((u & ((1ull << shift) - 1)) != 0);
	return (float)low * Pow2(shift);
}

float __floatundisf(uint64_t u)
{
	return FromU64(u);
}

float __floatdisf(int64_t a)
{
	if(a == (int32_t)a)
		return (float)(int32_t)a;
	return a < 0 ? -FromU64(-(uint64_t)a) : FromU64((uint64_t)a);
}

/* Truncation toward zero; out of range saturates, NaN gives 0. */
static uint64_t ToU64(float f)
{
	union { float f; uint32_t i; } u = { f };
	int e = (int)((u.i >> 23) & 255) - 127;
	if(e < 0)
		return 0;
	if(e >= 64)
		return ~0ull;
	uint64_t m = (u.i & 0x7FFFFF) | 0x800000;
	return e >= 23 ? m << (e - 23) : m >> (23 - e);
}

int64_t __fixsfdi(float f)
{
	if(f > -2147483648.f && f < 2147483648.f)
		return (int32_t)f;
	if(f != f)
		return 0;
	if(f >= 9223372036854775808.f)
		return INT64_MAX;
	if(f <= -9223372036854775808.f)
		return INT64_MIN;
	return f < 0.f ? -(int64_t)ToU64(-f) : (int64_t)ToU64(f);
}

uint64_t __fixunssfdi(float f)
{
	if(f > -1.f && f < 4294967296.f)
		return f > 0.f ? (uint32_t)f : 0;
	if(f != f || f < 0.f)
		return 0;
	return ToU64(f);
}

#endif
