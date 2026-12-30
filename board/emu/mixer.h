// The sound mixer of the core (chip/rtl/audio.sv) for the emulator: 16 channels, 48 kHz. --wav FILE writes what is heard; the picture of each
// second goes into the statistics: channels started, the most at a time, samples cut off. A channel that reads outside the memory for it is a fault.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
struct Mixer {
	struct Channel { uint32_t f[8] = {}, line = 0; uint64_t pos = 0; bool on = false; } ch[16];
	uint32_t select = 0; double next = 0; FILE *wav = nullptr; uint64_t samples = 0, cut = 0; uint32_t starts = 0, most = 0; int peak = 0; const uint8_t *mem = nullptr; std::function<void(const char *, uint32_t, uint32_t)> fault;
	static constexpr double PERIOD = 2083 * 10.;
	void to(double t) {
		if(next + PERIOD * 48000 < t && !wav) { bool any = false; for(auto &c : ch) any |= c.on; if(!any) next = t; }
		for(; next <= t; next += PERIOD) {
			int l = 0, r = 0; uint32_t n = 0;
			for(auto &c : ch) if(c.on) {
				++n; const uint32_t at = c.f[0] * 4 + uint32_t(c.pos >> 12) * 2; const int s = *reinterpret_cast<const int16_t *>(mem + (at & 0x1FFFFFE)); l += s * int(c.f[4] & 511) >> 8; r += s * int(c.f[4] >> 16 & 511) >> 8;
				c.pos += c.f[3] & 0xFFFF; if(c.f[0] * 4 + uint32_t(c.pos >> 12) * 2 >= c.f[1] * 4) { if(c.f[2]) c.pos -= uint64_t(c.f[1] * 4 - c.f[2] * 4) / 2 << 12; else c.on = false; }
			}
			if(n > most) most = n;
			auto sat = [&](int v) { if(v > 32767 || v < -32768) ++cut; return int16_t(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }; int16_t o[2] = {sat(l), sat(r)}; for(int v : {abs(int(o[0])), abs(int(o[1]))}) if(v > peak) peak = v;
			if(wav) { fwrite(o, 2, 2, wav); ++samples; }
		}
	}
	uint32_t read(double t) { to(t); uint32_t v = 0; for(int i = 0; i < 16; ++i) v |= uint32_t(ch[i].on) << i; return v; }
	void write(uint32_t a, uint32_t v, double t) {
		if(a == 0x80) { select = v & 0x7F; return; }
		to(t); Channel &c = ch[select & 15]; const uint32_t field = select >> 4; if(field != 5) { c.f[field] = v; return; }
		c.on = v & 1; c.pos = 0; if(!c.on) return;
		++starts; if(c.f[0] & 7 || c.f[1] & 7 || c.f[1] <= c.f[0] || c.f[1] * 4 > 0x2000000 || (c.f[2] && (c.f[2] < c.f[0] || c.f[2] >= c.f[1]))) { fault("SOUND WITH A WRONG PLACE", c.f[0] * 4, c.f[1] * 4); c.on = false; }
	}
	void open(const char *name) { wav = fopen(name, "wb"); header(); }
	void header() { uint32_t n = uint32_t(samples * 4), h[11] = {0x46464952, n + 36, 0x45564157, 0x20746D66, 16, 1 | 2 << 16, 48000, 192000, 4 | 16 << 16, 0x61746164, n}; fwrite(h, 4, 11, wav); }
	void close(double t) { to(t); if(!wav) return; rewind(wav); header(); fclose(wav); wav = nullptr; }
};
