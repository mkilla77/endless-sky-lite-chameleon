/* See save.h. CC0. */
#include "save.h"
#include "clock.h"
struct saves saves;
enum { HEAD = 0x56535345, PLACE = 0x50535345, PIECES = 64, PART = 8 };
static struct { u from, at, count; } piece[PIECES]; static u pieces; /* sectors of the file, and where they lie on the card */
static u entry, offset, first;                                 /* the file's own entry in the folder: sector, byte; its first cluster */
static u part[PART * 128]; static u opened;                    /* sd.again when the file was found: does it still count? */
static u crc32(u c, const void *from, u n) {
	static u t[256]; const u8 *p = from; if(!t[1]) for(u i = 0; i < 256; ++i) { u v = i; for(u j = 0; j < 8; ++j) v = v >> 1 ^ (v & 1 ? 0xEDB88320u : 0); t[i] = v; }
	c = ~c; while(n--) c = c >> 8 ^ t[(c ^ *p++) & 255];
	return ~c;
}
static u where(u s, u *n) { /* the card's sector of a sector of the file; *n becomes smaller if fewer follow each other there */
	for(u i = 0; i < pieces; ++i) if(s - piece[i].from < piece[i].count) { u rest = piece[i].count - (s - piece[i].from); if(*n > rest) *n = rest; return piece[i].at + (s - piece[i].from); }
	*n = 0; return 0;
}
static u get(u s, void *to_, u n) { u8 *to = to_; while(n) { u k = n, at = where(s, &k), r = k ? sdRead(at, to, k) : SD_ADDRESS; if(r) return r; s += k; to += k * 512; n -= k; } return 0; }
static u put(u s, const void *from_, u n) { const u8 *from = from_; while(n) { u k = n, at = where(s, &k), r = k ? sdWrite(at, from, k) : SD_ADDRESS; if(r) return r; s += k; from += k * 512; n -= k; } return 0; }
static u start(u p) { return SAVE_FIRST + p * SAVE_ROOM; }
static u unread; /* a place could not even be read */
static u good(u p, struct saves *s) { /* a place whose first sector and data are both right */
	if(get(start(p), part, 1)) { unread = 1; return 0; } if(part[0] != PLACE || part[1] != 1 || part[127] != crc32(0, part, 508)) return 0;
	*s = (struct saves){1, part[2], p, part[3], part[4], 0, 0, 0}; if(!s->number || !s->bytes || s->bytes > SAVE_MOST || part[5] != p) return 0;
	u c = 0; for(u at = 0; at < s->bytes; at += sizeof part) { u n = s->bytes - at < sizeof part ? s->bytes - at : sizeof part; if(get(start(p) + 1 + at / 512, part, (n + 511) / 512)) { unread = 1; return 0; } c = crc32(c, part, n); }
	return c == s->check;
}
const char *saveOpen(void) {
	struct file f; u r; saves = (struct saves){0, 0, 0, 0, 0, 0, 0, 0}; pieces = entry = 0; sdForbid();
	if((r = fatFind("ESLITE/SAVES.DAT", &f))) return r == FAT_NOTFOUND ? "THE CARD HAS NO FILE ESLITE/SAVES.DAT" : fatText(r);
	if(f.dir || f.size != SAVE_SECTORS * 512) return "ESLITE/SAVES.DAT HAS THE WRONG SIZE";
	entry = f.sector; offset = f.offset; first = f.first;
	u c = f.first, have = ~0u, s = 0; do { /* where it lies: the chain of clusters */
		if(c < 2 || c >= fat.clusters + 2) return fatText(FAT_BROKEN);
		u at = fat.data + (c - 2) * fat.per, n = SAVE_SECTORS - s < fat.per ? SAVE_SECTORS - s : fat.per;
		if(pieces && piece[pieces - 1].at + piece[pieces - 1].count == at) piece[pieces - 1].count += n;
		else { if(pieces == PIECES) return "ESLITE/SAVES.DAT LIES IN TOO MANY PIECES"; piece[pieces].from = s; piece[pieces].at = at; piece[pieces++].count = n; }
		s += n; if(have != c >> 7) { have = c >> 7; if((r = sdRead(fat.fat + have, part, 1))) return fatText(r); }
		c = part[c & 127] & 0x0FFFFFFF;
	} while(s < SAVE_SECTORS);
	if(c < 0x0FFFFFF8) return fatText(FAT_BROKEN); /* the chain must end where the file ends */
	if((r = get(0, part, 1))) return fatText(r);
	if(part[0] != HEAD || part[1] != 1 || part[2] != SAVE_SECTORS || part[3] != SAVE_FIRST || part[4] != SAVE_ROOM || part[127] != crc32(0, part, 508)) return "ESLITE/SAVES.DAT IS NOT A FILE FOR SAVED GAMES";
	struct saves a, b; unread = 0; u x = good(0, &a), y = good(1, &b); if(y && (!x || (int)(b.number - a.number) > 0)) saves = b; else if(x) saves = a;
	/* One place can be unreadable after the power went off while it was written: the other one counts. With no good place at all, nothing may be written. */
	if(!x && !y && unread) return "THE SAVED GAMES ON THE CARD CANNOT BE READ";
	saves.ready = 0;
	for(u i = 0; i < pieces; ++i) { /* not the head: its sector stays forbidden */
		u from = piece[i].from, at = piece[i].at, n = piece[i].count; if(from < SAVE_FIRST) { u k = SAVE_FIRST - from; if(k >= n) continue; at += k; n -= k; }
		if((r = sdAllow(at, n))) { sdForbid(); saves.number = 0; return fatText(r); }
	}
	saves.ready = 1; opened = sd.again; return 0;
}
const char *saveRead(void *to_) {
	u8 *to = to_; if(!saves.ready || !saves.number) return "NOTHING SAVED";
	u r, whole = saves.bytes / 512, rest = saves.bytes % 512; if((r = whole ? get(start(saves.place) + 1, to, whole) : 0)) return fatText(r);
	if(rest) { if((r = get(start(saves.place) + 1 + whole, part, 1))) return fatText(r); for(u i = 0; i < rest; ++i) to[whole * 512 + i] = ((u8 *)part)[i]; }
	return crc32(0, to, saves.bytes) == saves.check ? 0 : fatText(SD_CRC);
}
static const char *store(const void *from_, u n) {
	const u8 *from = from_; const u t = now(); u r, c, i;
	c = crc32(0, from, n); if(saves.number && saves.bytes == n && saves.check == c) { saves.time = now() - t; return 0; }
	const u p = saves.number ? 1 - saves.place : 0, s = start(p), whole = n / 512, rest = n % 512, number = saves.number + 1 ? saves.number + 1 : 1;
	if(whole && (r = put(s + 1, from, whole))) return fatText(r);
	if(rest) { for(i = 0; i < 128; ++i) part[i] = 0; for(i = 0; i < rest; ++i) ((u8 *)part)[i] = from[whole * 512 + i]; if((r = put(s + 1 + whole, part, 1))) return fatText(r); }
	u v = 0; for(u at = 0; at < n; at += sizeof part) { u k = n - at < sizeof part ? n - at : sizeof part; if((r = get(s + 1 + at / 512, part, (k + 511) / 512))) return fatText(r); v = crc32(v, part, k); }
	if(v != c) return "THE CARD DID NOT KEEP WHAT WAS WRITTEN";
	for(i = 0; i < 128; ++i) part[i] = 0;
	part[0] = PLACE; part[1] = 1; part[2] = number; part[3] = n; part[4] = c; part[5] = p; part[127] = crc32(0, part, 508);
	if((r = put(s, part, 1))) return fatText(r);
	for(i = 0; i < 128; ++i) part[i] = 0;
	if((r = get(s, part, 1))) return fatText(r);
	if(part[0] != PLACE || part[2] != number || part[127] != crc32(0, part, 508)) return "THE CARD DID NOT KEEP WHAT WAS WRITTEN";
	saves = (struct saves){1, number, p, n, c, now() - t, 0, 0}; return 0;
}
static const char *date(void) { /* the file's date in its folder = now. The folder's sector is read afresh, and it must still be the one that was found */
	struct clock at; const char *e = clockRead(&at); u r, c; u8 *d = (u8 *)part + offset; if(e) return e; if((r = entry ? sdRead(entry, part, 1) : SD_ADDRESS)) return fatText(r);
	for(u i = 0; i < 11; ++i) if(d[i] != (u8)"SAVES   DAT"[i]) return "THE FILE'S ENTRY IS NOT WHERE IT WAS";
	if(d[11] & 0x18 || ((d[21] << 8 | d[20]) << 16 | d[27] << 8 | d[26]) != (int)first || (d[31] << 24 | d[30] << 16 | d[29] << 8 | d[28]) != SAVE_SECTORS * 512) return "THE FILE'S ENTRY IS NOT WHERE IT WAS";
	const u when = clockFat(&at); d[22] = when; d[23] = when >> 8; d[18] = d[24] = when >> 16; d[19] = d[25] = when >> 24; c = crc32(0, part, 512); /* written at, last used on, written on */
	if((r = sdAllow(entry, 1))) return fatText(r); r = sdWrite(entry, part, 1); sdTake(); if(r || (r = sdRead(entry, part, 1))) return fatText(r);
	if(crc32(0, part, 512) != c) return "THE CARD DID NOT KEEP WHAT WAS WRITTEN"; saves.dated = when; return 0;
}
const char *saveWrite(const void *from, u n) {
	const char *e; u r; sd.slips = 0; if(!n || n > SAVE_MOST) return "TOO MUCH TO SAVE";
	for(u i = 0; ; ++i) {
		/* The card was started again since the file was found, so it may have been in a PC: look again where the file lies, and which save in it is the newest. */
		if(sd.again != opened) { if((r = fatMount())) return fatText(r); if((e = saveOpen())) return e; }
		if(!saves.ready) return "NO FILE FOR SAVED GAMES";
		const u number = saves.number; if(!(e = store(from, n))) { opened = sd.again; if(saves.number != number) saves.undated = sd.slips ? "THE CARD HAD TROUBLE" : date(); return 0; }
		if(i || sd.again == opened || sd.slips > 3) return e; /* more than three tries: enough */
	}
}
