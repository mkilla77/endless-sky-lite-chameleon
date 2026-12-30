/* Half the sample rate: a low-pass (windowed sinc, 63 taps, 9.9 of 22.05 kHz), then every second sample. A loop goes on at its ends. */
#include <math.h>
void half(const short *x, int n, int loop, short *out)
{
	double h[63], sum = 0;
	for(int i = 0; i < 63; ++i) {
		double t = (i - 31) * 0.449, w = 0.42 - 0.5 * cos(2 * M_PI * i / 62) + 0.08 * cos(4 * M_PI * i / 62);
		sum += h[i] = (t ? sin(M_PI * t) / (M_PI * t) : 1) * w;
	}
	for(int a = 0; a < n; a += 2) {
		double s = 0;
		for(int i = 0; i < 63; ++i) {
			int p = a + i - 31;
			if(loop) p = ((p % n) + n) % n;
			if(p >= 0 && p < n) s += x[p] * h[i];
		}
		s = rint(s / sum);
		out[a / 2] = s > 32767 ? 32767 : s < -32768 ? -32768 : (short)s;
	}
}
