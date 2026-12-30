/* save.c on the PC: savetest IMAGE [ROUNDS]. Many saves into the image's ESLITE/SAVES.DAT, with the power cut at every sector in turn, with cards that refuse
 * or lose blocks; after each one the file is opened again: the last finished save must be there, whole. And nothing outside the file may ever change, but for the
 * file's date in its folder, which comes last. CC0. */
#define _GNU_SOURCE
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../save.h"
#include "../clock.h"
struct card sd; const char *const sdText[] = {"OK", "NONE", "V", "READY", "REFUSED", "TIMEOUT", "TOKEN", "CRC", "ADDRESS", "WRITE", "OTHER", "CRASHED"}; static u8 *img, *orig, *unreadable;
static struct { u first, count; } area[65]; static u areas; static long writes, cutAt = -1; static int how, lose; static jmp_buf off;
u sdInit(void) { sd.ready = 1; return 0; }
u sdRead(u s, void *to, u n) { if((size_t)to & 3 || !n || s + n > sd.sectors) return SD_ADDRESS; for(u i = 0; i < n; ++i) if(unreadable[s + i]) return SD_BADTOKEN; memcpy(to, img + (size_t)s * 512, (size_t)n * 512); return 0; }
u sdAllow(u a, u n) { if(areas == 65) return SD_ADDRESS; area[areas].first = a; area[areas++].count = n; return 0; }
void sdForbid(void) { areas = 0; }
void sdTake(void) { if(areas) --areas; }
static u tick, entry; /* the clock: every third time it cannot be read; entry: where the file's entry in the folder lies in the image */
const char *clockRead(struct clock *c) { ++tick; *c = (struct clock){2026 + tick % 70, 1 + tick % 12, 1 + tick % 28, tick % 24, tick % 60, tick * 7 % 60}; return tick % 3 ? 0 : "NO CLOCK"; }
u clockFat(const struct clock *c) { return (c->year - 1980) << 25 | c->month << 21 | c->day << 16 | c->hour << 11 | c->minute << 5 | c->second >> 1; }
static u inFolder(void) { return img[entry + 25] << 24 | img[entry + 24] << 16 | img[entry + 23] << 8 | img[entry + 22]; }
static int onlyDate(void) { for(u i = entry & ~511u, k = 0; k < 512; ++k) if(img[i + k] != orig[i + k] && !((i + k >= entry + 22 && i + k < entry + 26) || i + k == entry + 18 || i + k == entry + 19)) return 0; return img[entry + 18] == img[entry + 24] && img[entry + 19] == img[entry + 25]; }
u sdWrite(u s, const void *from, u n) {
	u i; for(i = 0; i < areas; ++i) if(s >= area[i].first && s + n <= area[i].first + area[i].count) break; if(i == areas || !n) return SD_ADDRESS;
	for(i = 0; i < n; ++i, ++writes) {
		u8 *d = img + (size_t)(s + i) * 512; const u8 *f = (const u8 *)from + i * 512;
		if(writes == cutAt) { /* the power goes off in the middle of this sector */
			if(how == 0) ; else if(how == 1) memcpy(d, f, rand() % 512); else if(how == 2) for(int k = 0; k < 512; ++k) d[k] = rand(); else if(how == 3) unreadable[s + i] = 1; else memset(d, 0xFF, 512);
			longjmp(off, 1);
		}
		if(lose == 1 && rand() % 40 == 0) return SD_WRITEERROR;
		if(lose == 3 && rand() % 60 == 0) { ++sd.again; areas = 0; return SD_REFUSED; } /* it had to be started again and may have been out */
		if(lose == 4 && rand() % 60 == 0) ++sd.again; /* it had to be started again, but goes on */
		if(lose == 2 && rand() % 40 == 0) continue; /* says yes and forgets it */
		memcpy(d, f, 512); unreadable[s + i] = 0;
	}
	return 0;
}
static u8 *text(u number, u *n) { /* the bytes of save "number", the last few remembered */
	static u8 b[4][SAVE_MOST + 8]; static u is[4], len[4], k; for(u i = 0; i < 4; ++i) if(is[i] == number) { *n = len[i]; return b[i]; }
	k = (k + 1) % 4; is[k] = number; u v = number * 2654435761u | 1; *n = len[k] = number == 3 ? SAVE_MOST : number % 7 == 0 ? 512 * (1 + (v >> 8) % 100) : 1 + (v >> 8) % 150000; for(u i = 0; i < *n; i += 4) { v ^= v << 13; v ^= v >> 17; v ^= v << 5; memcpy(b[k] + i, &v, 4); } return b[k];
}
static u further(u k, u all) { if(k < 2 || k + 4 > all) return k + 1; k += 1 + (u)rand() % (all / 3 + 1); return k + 3 > all ? all - 3 : k; }
static int bad; static u8 back[SAVE_MOST + 4];
static int holds(u number) { u n; u8 *t = text(number, &n); return saves.bytes == n && !saveRead(back) && !memcmp(back, t, n); }
int main(int c, char **v) {
	FILE *h = fopen(v[1], "rb"); fseek(h, 0, SEEK_END); long size = ftell(h); rewind(h); img = malloc(size); orig = malloc(size); if(fread(img, 1, size, h) != (size_t)size) return 9; fclose(h); memcpy(orig, img, size);
	sd.sectors = size / 512; unreadable = calloc(sd.sectors, 1); u r = fatMount(); if(r) { printf("mount: %s\n", fatText(r)); return 1; }
	for(u k = 0; k + 32 <= (u)size; k += 32) if(!memcmp(img + k, "SAVES   DAT", 11)) { entry = k; break; }
	const char *e = saveOpen(); if(e) { printf("%s\n", e); return areas ? 3 : 2; } if(saves.number) { puts("not empty"); return 1; }
	const int rounds = c > 2 ? atoi(v[2]) : 60; u have = 0, n; long cuts = 0, dates = 0, torn = 0, lost = 0, kept = 0, trouble = 0;
	for(int i = 1; i <= rounds && !bad; ++i) {
		u8 *t = text(i, &n); u all = (n + 511) / 512 + 1; /* this save, cut at some of its sectors, always the first and the last three */
		for(volatile u k = 0; k <= all + 1; k = k >= all ? k + 1 : further(k, all)) for(how = 0; how < 5; ++how) {
			volatile int cut = 0; lose = 0; writes = 0; cutAt = k <= all ? (long)k : -1; if(k > all) tick = (i + 1) % 3; if(k == all) tick = 0; /* the clock can be read: the cut comes in the folder's sector */
			if(!setjmp(off)) { e = saveWrite(t, n); if(e) { ++bad; printf("save %d: %s\n", i, e); } else if(k > all && writes) { if(saves.dated ? saves.dated != inFolder() || !onlyDate() : !saves.undated) { ++bad; printf("save %d: WRONG DATE\n", i); } dates += saves.dated != 0; } } else { ++cuts; cut = 1; }
			if(k == all && cut) { /* a folder's sector that is only half written: the file itself must be whole. A tool on the PC can still find it (cardsaves.py find) */
				const u at = entry / 512; if(unreadable[at] || !onlyDate()) { ++torn; memcpy(img + at * 512, orig + at * 512, 512); unreadable[at] = 0; } fatMount(); }
			cutAt = -1; e = saveOpen(); u done = saves.number ? holds(i) : 0;
			if(e && !(have == 0 && how == 3)) { ++bad; printf("save %d cut at %u (%d): %s\n", i, k, how, e); } else if(!e && !done && !(have ? holds(have) : saves.number == 0)) { ++bad; printf("save %d cut at %u (%d): NEITHER THE NEW NOR THE OLD SAVE (number %u)\n", i, k, how, saves.number); }
			if(k >= all && !done) { ++bad; printf("save %d: finished, but not there\n", i); }
			if(done) ++kept; else ++lost;
			if(e) memset(unreadable, 0, sd.sectors), saveOpen();
			if(done && k <= all) { /* it was complete although the power went off at its end: go back to the save before it */ if(have) { u m; u8 *o = text(have, &m); saveWrite(o, m); } }
		}
		have = i; if(!holds(i)) { ++bad; puts("the finished save is not there"); }
		for(int k = 0; k < 12; ++k) { /* a card that refuses or forgets blocks, or has to be started again: the save says so, and the one before it lives */
			lose = 1 + k % 4; u m; u8 *x = text(100000 + 10 * i + k, &m); srand(i * 10 + k); e = saveWrite(x, m); lose = 0; if(!e) { have = 100000 + 10 * i + k; if(!holds(have)) { ++bad; puts("said to be saved, but is not"); } } else { ++trouble; saveOpen(); if(!holds(have)) { ++bad; printf("after \"%s\" the save before it is gone\n", e); } }
		}
		{ u8 *x = text(i, &n); if((e = saveWrite(x, n))) { ++bad; puts(e); } have = i; long w = writes; saveWrite(x, n); if(w != writes) { ++bad; puts("wrote the same save again"); } }
	}
	if(rounds > 1 && (!dates || !torn)) { ++bad; puts("no date was looked at, or no cut came in the folder's sector"); }
	{ /* The card was in a PC while the game ran: the file is gone, or lies elsewhere. Nothing may be written to its old place. */
		u8 *was = malloc(size); struct file f; u k = 0, m; u8 *x = text(900001, &m); memcpy(was, img, size); for(; k + 32 <= (u)size && memcmp(img + k, "SAVES   DAT", 11); k += 32) ;
		if(k + 32 > (u)size) { ++bad; puts("no entry of the file found"); } else {
			memcpy(img + k, "SAVEX   DAT", 11); memcpy(was, img, size); ++sd.again; areas = 0; e = saveWrite(x, m); if(!e || memcmp(was, img, size)) { ++bad; printf("the file was gone: %s, %s\n", e ? e : "no error", memcmp(was, img, size) ? "WROTE ANYWAY" : "nothing written"); }
			memcpy(img + k, "SAVES   DAT", 11); if((e = saveWrite(x, m))) { ++bad; printf("the file is back: %s\n", e); } else if(!holds(900001)) { ++bad; puts("the file is back: the save is not there"); }
			(void)f; }
		free(was); }
	/* nothing outside */
	long changed = 0; for(u s = 0; s < sd.sectors; ++s) if(memcmp(img + (size_t)s * 512, orig + (size_t)s * 512, 512)) { u i; for(i = 0; i < areas; ++i) if(s - area[i].first < area[i].count) break; if(i == areas && !(s == entry / 512 && onlyDate())) { ++bad; printf("CHANGED OUTSIDE THE FILE: sector %u\n", s); } ++changed; }
	{ u8 x[512]; if(sdWrite(area[0].first - 1, x, 1) != SD_ADDRESS || sdWrite(area[areas - 1].first + area[areas - 1].count - 1, x, 2) != SD_ADDRESS || sdWrite(0, x, 1) != SD_ADDRESS) { ++bad; puts("wrote outside"); } }
	printf("%s: file in %u piece(s), %d saves, %ld power cuts (%ld times the new save was there, %ld times the old one), %ld refused saves, %ld dates, %ld folders hurt by a cut, %ld sectors changed, all inside the file but the date: %s\n", v[1], areas, rounds, cuts, kept, lost, trouble, dates, torn, changed, bad ? "NO, WRONG" : "ok"); return bad ? 1 : 0;
}
