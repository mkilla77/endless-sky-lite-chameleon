#include "snd.h"
static void set(u ch, u field, u v) { while(IO(0x80) >> 16 & 1) ; IO(0x80) = ch | field << 4; IO(0x84) = v; }
void sndVolume(u ch, u l, u r) { set(ch, 4, l | r << 16); }
void sndStop(u ch) { set(ch, 5, 0); }
void sndPlay(u ch, const struct sound *s, u rate, u l, u r) {
	if(!rate) rate = s->rate; u step = (rate * 256 + 1500) / 3000; if(step > 65535) step = 65535; /* rate / 48000 * 4096 */
	set(ch, 5, 0); set(ch, 0, s->at / 4); set(ch, 1, (s->at + s->bytes) / 4); set(ch, 2, s->loop ? s->at / 4 : 0); set(ch, 3, step); set(ch, 4, l | r << 16); set(ch, 5, 1);
}
static u le(const u8 *p, u n) { u v = 0; while(n--) v = v << 8 | p[n]; return v; }
u sndWav(const char *path, u to, u room, struct sound *s) {
	struct file f; u8 h[24]; u r = fatFind(path, &f), at = 12, ok = 0; if(r) return r; if(f.size < 44 || (r = fatRead(&f, 0, h, 12))) return r ? r : 100;
	if(le(h, 4) != 0x46464952 || le(h + 8, 4) != 0x45564157) return 100;
	for(u i = 0; i < 40 && at + 8 <= f.size; ++i) {
		if((r = fatRead(&f, at, h, 8))) return r; u id = le(h, 4), n = le(h + 4, 4); at += 8;
		if(id == 0x20746D66 && n >= 16) { if((r = fatRead(&f, at, h, 16))) return r; ok = (le(h, 2) == 1 || le(h, 2) == 0xFFFE) && le(h + 2, 2) == 1 && le(h + 14, 2) == 16; s->rate = le(h + 4, 4); }
		else if(id == 0x61746164) {
			if(n > f.size - at) n = f.size - at; n &= ~1u; if(!ok || !n || n + 32 > room || to & 31) return 100;
			if((r = fatRead(&f, at, (void *)to, n))) return r;
			u len = 0, dot = 0; while(path[len]) { if(path[len] == '.') dot = len; ++len; } s->loop = dot && path[dot - 1] == '~';
			s->at = to; if(s->loop) s->bytes = n & ~31u; else { while(n & 31) { *(volatile u16 *)(to + n) = 0; n += 2; } s->bytes = n; } return s->bytes ? 0 : 100;
		}
		if(n > f.size) return 100; at += n + (n & 1);
	}
	return 100;
}
void sndSine(u to, struct sound *s, u size) { /* sin(x + w) = 2 cos(w) sin(x) - sin(x - w), w = 2 pi / 1024; 17 bits behind the point */
	long long a = 0, b = 6588356ll * size >> 13;  /* sin(w) = 6588356 / 2^30 */
	for(u i = 0; i < 1024; ++i) { *(volatile short *)(to + 2 * i) = (short)((a + (1 << 16)) >> 17); long long n = ((2147443222ll * b + (1 << 29)) >> 30) - a; a = b; b = n; }
	*s = (struct sound){to, 2048, 48000, 1};
}
