/* See clock.h. PCF2123 data sheet: registers 0 control (bit 7 test, 5 stopped, 2 counts 12 hours), 2 seconds (bit 7: the clock has stood still since it was
 * set), 3 minutes, 4 hours, 5 day, 6 day of the week, 7 month, 8 year; two decimal digits each. CC0. */
#include "clock.h"
static u byte(u v) { IO(0x44) = v; while(IO(0x48) & 1) ; return IO(0x40) & 255; }
static void ask(u8 *r) { /* at 250 kHz, the speed that the Chameleon's own menu uses */
	while(IO(0x48) & 1) ; IO(0x48) = 199; IO(0x48) = 199 | 1 << 10; byte(0x90); for(u i = 0; i < 9; ++i) r[i] = byte(255); IO(0x48) = 199; byte(255);
}
static u two(u v) { return (v & 15) > 9 || v >> 4 > 9 ? 255 : (v >> 4) * 10 + (v & 15); }
const char *clockRead(struct clock *c) {
	static const u8 days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}; u8 r[9], again[9]; u i, k; if(IO(0x58) < CLOCK_CORE) return "THIS CORE CANNOT READ THE CLOCK";
	for(k = 0; ; ++k) { ask(r); ask(again); for(i = 0; i < 9 && r[i] == again[i]; ++i) ; if(i == 9) break; if(k == 4) return "THE CLOCK CHIP DOES NOT ANSWER RIGHT"; } /* two equal answers; the second may just have changed */
	if(r[0] == 255 || r[0] & 0xA0) return "THE CLOCK CHIP DOES NOT ANSWER RIGHT"; if(r[2] & 0x80) return "THE CLOCK HAS STOOD STILL: SET IT IN THE CHAMELEON'S MENU";
	const u h = two(r[4] & (r[0] & 4 ? 0x1F : 0x3F));
	*c = (struct clock){2000 + two(r[8]), two(r[7] & 0x1F), two(r[5] & 0x3F), r[0] & 4 ? h % 12 + (r[4] & 32 ? 12 : 0) : h, two(r[3] & 0x7F), two(r[2])};
	if(c->year > 2099 || c->month - 1 > 11 || c->day - 1 >= days[c->month - 1] + (u)(c->month == 2 && !(c->year & 3)) || h > (r[0] & 4 ? 12 : 23) || c->minute > 59 || c->second > 59) return "THE CLOCK CHIP DOES NOT ANSWER RIGHT";
	return c->year < 2026 ? "THE CLOCK IS NOT SET" : 0; /* older than this program */
}
u clockFat(const struct clock *c) { return (c->year - 1980) << 25 | c->month << 21 | c->day << 16 | c->hour << 11 | c->minute << 5 | c->second >> 1; }
