/* FAT32, reading only (Microsoft's FAT specification 1.03). Everything read from the card is checked before it is used: a broken card gives an
 * error, not a crash or an endless loop. CC0. */
#include "fat.h"
struct fatinfo fat;
static u buf[128], bufAt = ~0u, tab[128], tabAt = ~0u;       /* one sector of data or directory, one of the FAT */
static u load(u *b, u *have, u s) { if(*have == s) return 0; *have = ~0u; u r = sdRead(s, b, 1); if(!r) *have = s; return r; }
static u le(const void *p, u n) { const u8 *b = p; u v = 0; while(n--) v = v << 8 | b[n]; return v; }
const char *fatText(u e) {
	static const char *const t[] = {"NO FAT32 FILE SYSTEM", "THE CARD IS EXFAT: PLEASE FORMAT IT AS FAT32", "THE CARD IS FAT12 OR FAT16: PLEASE FORMAT IT AS FAT32", "FILE NOT FOUND", "THE FILE SYSTEM IS DAMAGED", "END OF THE FILE"};
	return e < FAT_NONE ? sdText[e <= SD_CRASHED ? e : SD_ADDRESS] : t[e <= FAT_END ? e - FAT_NONE : 4];
}
static u volume(u s) { /* is there a FAT32 volume at sector s? */
	u r = load(buf, &bufAt, s); if(r) return r;
	const u8 *b = (const u8 *)buf; if(le(b + 510, 2) != 0xAA55) return FAT_NONE;
	if(le(b + 3, 4) == 0x41465845) return FAT_EXFAT; /* "EXFA" */
	u per = b[13], res = le(b + 14, 2), n = b[16], total = le(b + 32, 4), size = le(b + 36, 4);
	if((b[0] != 0xEB && b[0] != 0xE9) || le(b + 11, 2) != 512 || !per || per & (per - 1) || !res || !n || n > 2) return FAT_NONE;
	if(le(b + 22, 2)) return FAT_KIND;
	if(!size || size > 1u << 22 || total > sd.sectors - s) return FAT_BROKEN;
	u head = res + n * size; if(total <= head) return FAT_BROKEN;
	fat.start = s; fat.fat = s + res; fat.data = s + head; fat.per = per; fat.clusters = (total - head) / per; fat.root = le(b + 44, 4); fat.type = 32;
	if(fat.clusters < 65525) return FAT_KIND;
	if(fat.clusters + 2 > size * 128 || fat.root < 2 || fat.root >= fat.clusters + 2) return FAT_BROKEN;
	fat.ok = 1; return 0;
}
u fatMount(void) {
	fat.ok = 0; bufAt = tabAt = ~0u; u r = sd.ready ? 0 : sdInit(), best = FAT_NONE, at[4]; if(r) return r;
	r = volume(0); if(r != FAT_NONE) return r;
	if((r = load(buf, &bufAt, 0))) return r;
	const u8 *b = (const u8 *)buf; if(le(b + 510, 2) != 0xAA55) return FAT_NONE;
	for(u i = 0; i < 4; ++i) { const u8 *p = b + 446 + 16 * i; at[i] = p[4] ? le(p + 8, 4) : 0; }
	for(u i = 0; i < 4; ++i) if(at[i] && at[i] < sd.sectors) { r = volume(at[i]); if(!r || r < FAT_NONE) return r; if(r != FAT_NONE) best = r; }
	return best;
}
static u next(u *c) { /* the cluster after *c; FAT_END at the end of the chain */
	u r = load(tab, &tabAt, fat.fat + (*c >> 7)); if(r) return r;
	u n = tab[*c & 127] & 0x0FFFFFFF; if(n >= 0x0FFFFFF8) return FAT_END; if(n < 2 || n >= fat.clusters + 2) return FAT_BROKEN;
	*c = n; return 0;
}
static u sector(u c) { return fat.data + (c - 2) * fat.per; }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static u equal(const char *a, const char *b, u n) { while(n && *b && low(*a) == low(*b)) { ++a; ++b; --n; } return !n && !*b; } /* a: n characters */

struct look { const char *name; u n; struct file *f; };
static u match(void *w, const char *name, const struct file *f) { struct look *l = w; if(!equal(l->name, name, l->n)) return 0; *l->f = *f; return 1; }
static u list(u c, u (*each)(void *, const char *, const struct file *, const char *), void *with) {
	static char name[261]; static const u8 where[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}; u want = 0, check = 0, r;
	for(u k = 0; k < fat.clusters && k < 65536 / fat.per + 1; ++k) { /* a directory has at most 2 MB */
		for(u s = 0; s < fat.per; ++s) for(u e = 0; e < 512; e += 32) {
			if((r = load(buf, &bufAt, sector(c) + s))) return r; /* "each" may have used the buffer */
			const u8 *d = (const u8 *)buf + e; if(!d[0]) return FAT_END; if(d[0] == 0xE5) { want = 0; continue; }
			if((d[11] & 0x3F) == 0x0F) { /* a piece of a long name, the last piece first */
				u n = d[0] & 63; if(d[0] & 64) { want = n; check = d[13]; if(!n || n > 20) want = 0; else name[13 * n] = 0; }
				if(!want || n != want || check != d[13]) { want = 0; continue; }
				for(u i = 0; i < 13; ++i) { u ch = le(d + where[i], 2); name[13 * (n - 1) + i] = ch == 0xFFFF ? 0 : ch > 126 ? '?' : ch; }
				if(!--want) want = 100; continue; /* 100: complete */
			}
			u sum = 0; for(u i = 0; i < 11; ++i) sum = ((sum << 7 | sum >> 1) + d[i]) & 255;
			char s83[13]; u n = 0, m; for(m = 8; m && d[m - 1] == ' '; --m) ; for(u i = 0; i < m; ++i) s83[n++] = d[12] & 8 ? low(d[i]) : d[i];
			for(m = 3; m && d[7 + m] == ' '; --m) ; if(m) s83[n++] = '.'; for(u i = 0; i < m; ++i) s83[n++] = d[12] & 16 ? low(d[8 + i]) : d[8 + i]; s83[n] = 0;
			const char *use = want == 100 && sum == check ? name : s83; want = 0;
			if(d[11] & 8 || d[0] == '.') continue;
			struct file f = {(le(d + 20, 2) << 16 | le(d + 26, 2)) & 0x0FFFFFFF, le(d + 28, 4), d[11] >> 4 & 1, 0, 0, sector(c) + s, e}; f.cluster = f.first;
			if((f.dir || f.size) && (f.first < 2 || f.first >= fat.clusters + 2)) return FAT_BROKEN;
			if((r = each(with, use, &f, s83))) return 0;
		}
		if((r = next(&c))) return r;
	}
	return FAT_BROKEN;
}
static u either(void *w, const char *name, const struct file *f, const char *s83) { return match(w, name, f) || match(w, s83, f); }
u fatFind(const char *p, struct file *f) {
	if(!fat.ok) return FAT_NONE;
	*f = (struct file){fat.root, 0, 1, 0, fat.root, 0, 0};
	for(;;) {
		while(*p == '/') ++p; if(!*p) return 0; if(!f->dir) return FAT_NOTFOUND;
		struct look l = {p, 0, f}; while(p[l.n] && p[l.n] != '/') ++l.n; u r = list(f->first, either, &l); if(r) return r == FAT_END ? FAT_NOTFOUND : r; p += l.n;
	}
}
struct give { u (*each)(void *, const char *, const struct file *); void *with; };
static u pass(void *w, const char *name, const struct file *f, const char *s83) { (void)s83; struct give *g = w; return g->each(g->with, name, f); }
u fatList(struct file *d, u (*each)(void *, const char *, const struct file *), void *with) { struct give g = {each, with}; if(!fat.ok || !d->dir) return FAT_NOTFOUND; u r = list(d->first, pass, &g); return r == FAT_END ? 0 : r; }
u fatRead(struct file *f, u from, void *to_, u n) {
	u8 *to = to_; u r; if(from > f->size || n > f->size - from) return FAT_END;
	while(n) {
		u s = from >> 9, k = s / fat.per, in = s % fat.per; if(k < f->at) { f->at = 0; f->cluster = f->first; }
		while(f->at < k) { if((r = next(&f->cluster))) return r == FAT_END ? FAT_BROKEN : r; ++f->at; }
		if(from & 511 || n < 512 || (__SIZE_TYPE__)to & 3) { /* a piece of a sector */
			if((r = load(buf, &bufAt, sector(f->cluster) + in))) return r;
			u o = from & 511, m = 512 - o < n ? 512 - o : n; const u8 *b = (const u8 *)buf + o; for(u i = 0; i < m; ++i) to[i] = b[i]; to += m; from += m; n -= m; continue;
		}
		u at = sector(f->cluster) + in, run = fat.per - in, want = n >> 9; /* clusters that follow each other are read together */
		while(run < want) { u c = f->cluster; if((r = next(&c))) return r == FAT_END ? FAT_BROKEN : r; if(c != f->cluster + 1) break; f->cluster = c; ++f->at; run += fat.per; }
		if(run > want) run = want; if((r = sdRead(at, to, run))) return r; to += run * 512; from += run * 512; n -= run * 512;
	}
	return 0;
}
