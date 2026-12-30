/* Writing to the card on the exact chip (savechip.sh): the boot program starts this from ESLITE.BIN. It opens ESLITE/SAVES.DAT and saves three times,
 * reads back, asks for writes that are forbidden, and leaves its words at 100000 for the PC: "SAVT", step, errors, numbers, times and dates. CC0. */
#include "../../soft/save.h"
#include "../../soft/clock.h"
#define SAY ((vu *)0x100000)
void *memcpy(void *a, const void *b, __SIZE_TYPE__ n) { u8 *p = a; const u8 *q = b; while(n--) *p++ = *q++; return a; }
void *memset(void *a, int v, __SIZE_TYPE__ n) { u8 *p = a; while(n--) *p++ = v; return a; }
static const u size[3] = {1700, 10240, 4999};
static void fill(u8 *p, u n, u v) { for(u i = 0; i < n; ++i) { v ^= v << 13; v ^= v >> 17; v ^= v << 5; p[i] = v; } }
int main(void) {
	u8 *a = (u8 *)0x200000, *b = (u8 *)0x300000; u bad = 0, r; const char *e; for(u i = 0; i < 32; ++i) SAY[i] = 0;
	r = fatMount(); SAY[3] = r; e = r ? "" : saveOpen(); if(e) { SAY[4] = 1; ++bad; } SAY[5] = saves.number; SAY[6] = sdDivider; if(!bad) for(u k = 0; k < 3; ++k) {
		fill(a, size[k], k * 77 + 5 + saves.number); e = saveWrite(a + (k == 2), size[k] - (k == 2)); if(e) { ++bad; SAY[20 + k] = sd.lastError + 100; } SAY[8 + k] = saves.time; SAY[12 + k] = saves.number; SAY[24 + k] = saves.dated; SAY[28 + k] = saves.undated ? 1 + saves.undated[10] : 0;
		if(saveOpen() || saves.number != SAY[12 + k] || saveRead(b)) ++bad; else for(u i = 0; i < saves.bytes; ++i) if(a[i + (k == 2)] != b[i]) { ++bad; break; }
		SAY[1] = k + 1;
	}
	if(sdWrite(fat.start, a, 1) != SD_ADDRESS || sdWrite(fat.fat, a, 1) != SD_ADDRESS || sdWrite(0, a, 1) != SD_ADDRESS) ++bad;
	SAY[2] = bad; SAY[7] = sd.retries; SAY[0] = 0x54564153; for(;;) ;
}
