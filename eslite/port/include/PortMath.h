// ES-lite: sine and cosine of one angle. The C library brings the angle into the range of a quarter turn twice, which
// is most of the work; here it is done once. The results are those of sinf() and cosf() (newlib's sf_sin.c, sf_cos.c).
#pragma once
#include "PortCheck.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#ifdef __riscv
extern "C" {
	float __kernel_sinf(float x, float y, int iy);
	float __kernel_cosf(float x, float y);
	int32_t __ieee754_rem_pio2f(float x, float *y);
}
#endif

namespace PortMath {
#ifdef __riscv
	inline std::pair<float, float> SinCos(float x)
	{
		std::pair<float, float> r;
		uint32_t bits;
		std::memcpy(&bits, &x, 4);
		bits &= 0x7fffffff;
		if(bits <= 0x3f490fd8)
			r = {__kernel_sinf(x, 0.f, 0), __kernel_cosf(x, 0.f)};
		else if(bits >= 0x7f800000)
			r = {x - x, x - x};
		else
		{
			float y[2];
			const int n = __ieee754_rem_pio2f(x, y);
			const float s = __kernel_sinf(y[0], y[1], 1), c = __kernel_cosf(y[0], y[1]);
			switch(n & 3)
			{
				case 0: r = {s, c}; break;
				case 1: r = {c, -s}; break;
				case 2: r = {-s, -c}; break;
				default: r = {-c, s};
			}
		}
		if(PortCheck::enabled && (r.first != std::sin(x) || r.second != std::cos(x)))
			PortCheck::Fail("sine and cosine");
		return r;
	}
#else
	inline std::pair<double, double> SinCos(double x) { return {std::sin(x), std::cos(x)}; }
#endif
}
