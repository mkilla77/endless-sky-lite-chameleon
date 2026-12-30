// clock.c on the PC against the model of the clock chip (chip/sim/devices.h): every hour from 2026 to the end of 2099 in 24 and 12 hour counting, compared with the C library;
// a stopped, a missing and a wrong chip; an older core. CC0.
#include "../../chip/sim/devices.h"
#include <initializer_list>
typedef unsigned u; static RtcModel rtc; static u core = 0x26123001, ctl = 0, sh = ~0u; static bool noise = false; static long asked = 0;
struct Reg { u o;
	operator u() const { switch(o) { case 0x40: return sh; case 0x48: return 0; case 0x58: return core; } return 0; }
	void operator=(u v) { if(o == 0x48) { ctl = v; rtc.select((v & 0x500) == 0x400, 0); } else if(o == 0x44) { if(rtc.sel && (ctl & 255) < 9) rtc.fault("faster than 5 MHz"); int r = rtc.next(); rtc.take(v); if(noise && ++asked && rand() % 40 == 0) r ^= 1 << rand() % 8; sh = sh << 8 | r; } } };
#define IO(o) (Reg{(u)(o)})
#include "../clock.c"
int main() {
	struct clock c; long n = 0, bad = 0; for(int half = 0; half < 2; ++half) { rtc.half = half; for(time_t t = 1767225600; t < 4102444800; t += 3599 + n % 3, ++n) { // 2026-01-01 to 2099-12-31
		rtc.base = t; const char *e = clockRead(&c); tm d; gmtime_r(&t, &d); u f = clockFat(&c);
		if(e || c.year != u(d.tm_year + 1900) || c.month != u(d.tm_mon + 1) || c.day != u(d.tm_mday) || c.hour != u(d.tm_hour) || c.minute != u(d.tm_min) || c.second != u(d.tm_sec) || (f >> 25) + 1980 != c.year || (f >> 21 & 15) != c.month || (f >> 16 & 31) != c.day || (f >> 11 & 31) != c.hour || (f >> 5 & 63) != c.minute || (f & 31) != c.second / 2) { if(bad++ < 5) printf("WRONG at %lld: %s %u-%u-%u %u:%u:%u\n", (long long)t, e ? e : "", c.year, c.month, c.day, c.hour, c.minute, c.second); } } }
	printf("%ld times right, %ld wrong\n", n - bad, bad); rtc.half = false; auto say = [&](const char *what, const char *want) { const char *e = clockRead(&c); const bool ok = e && strstr(e, want); bad += !ok; printf("%s %s: %s\n", ok ? "ok" : "WRONG", what, e ? e : "taken for good"); };
	rtc.base = 946684800; say("2000-01-01", "NOT SET"); rtc.base = 1798633496; rtc.stopped = true; say("empty battery", "STOOD STILL"); rtc.stopped = false; rtc.there = false; say("no chip", "NOT ANSWER"); rtc.there = true; core = 0x26122901; say("older core", "CANNOT READ"); core = 0x26123001;
	long wrong = 0, none = 0; noise = true; for(int i = 0; i < 200000; ++i) { rtc.base = 1798633496 + i * 977l; const char *e = clockRead(&c); tm d; gmtime_r(&rtc.base, &d); if(e) ++none; else if(c.second != u(d.tm_sec) || c.minute != u(d.tm_min) || c.hour != u(d.tm_hour) || c.day != u(d.tm_mday) || c.month != u(d.tm_mon + 1)) ++wrong; }
	printf("a line on which one byte in 40 is hurt: %ld of 200000 refused, %ld wrong times taken (at most 200: the same bit hurt twice)\n", none, wrong); bad += (wrong > 200) + rtc.bad; puts(bad ? "clocktest: WRONG" : "clocktest: all right"); return bad ? 1 : 0;
}
