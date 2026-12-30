/* fat.c on the PC against an image: fattest IMAGE FOLDER: every file of the folder must be found and be the same, whole and in random pieces; then the image is damaged. CC0. */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../fat.h"
struct card sd; const char *const sdText[] = {"", "", "", "", "", "", "", "", "", "", "", ""}; static u8 *img; static long reads, sectors; static u hurt;
u sdInit(void) { sd.ready = 1; return 0; }
u sdRead(u s, void *to, u n) { if((size_t)to & 3 || s + n > sd.sectors || s + n < s) { return SD_ADDRESS; } memcpy(to, img + (size_t)s * 512, (size_t)n * 512); ++reads; sectors += n; if(hurt && rand() % hurt == 0) ((u8 *)to)[rand() % (n * 512)] ^= 1 << (rand() & 7); return 0; }
static int files, dirs, bad; static char root[512];
static u count(void *w, const char *n, const struct file *f) { (void)n; (void)f; ++*(int *)w; return 0; }
static void walk(const char *rel, int check) {
	char p[2048]; snprintf(p, sizeof p, "%s/%s", root, rel); DIR *d = opendir(p); struct dirent *e; int n = 0, m = 0; struct file f;
	while((e = readdir(d))) if(strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
		char q[1024]; snprintf(q, sizeof q, "%s%s%s", rel, *rel ? "/" : "", e->d_name); ++n; struct stat s; snprintf(p, sizeof p, "%s/%s", root, q); stat(p, &s);
		if(S_ISDIR(s.st_mode)) { ++dirs; walk(q, check); continue; }
		++files; for(char *c = q; *c; ++c) if(rand() & 1 && *c >= 'a' && *c <= 'z') *c -= 32;
		u r = fatFind(q, &f); if(!check) { if(!r && f.size < 1 << 22) { void *b = malloc(f.size + 4); fatRead(&f, 0, b, f.size); free(b); } continue; }
		FILE *h = fopen(p, "rb"); u8 *a = malloc(s.st_size + 8), *b = malloc(s.st_size + 8); if(fread(a, 1, s.st_size, h) != (size_t)s.st_size) exit(9); fclose(h);
		if(r || f.size != s.st_size || (r = fatRead(&f, 0, b, f.size)) || memcmp(a, b, f.size)) { ++bad; printf("WRONG: %s (%u: %s)\n", q, r, fatText(r)); }
		for(int i = 0; i < 40 && f.size; ++i) { u o = rand() % f.size, l = rand() % (f.size - o + 1); if(l > 100000) l = 100000; u8 *t = b + (rand() & 3); memset(b, 0, l + 4); if((r = fatRead(&f, o, t, l)) || memcmp(a + o, t, l)) { ++bad; printf("WRONG piece: %s at %u, %u bytes\n", q, o, l); } }
		if(fatRead(&f, f.size, b, 1) != FAT_END) { ++bad; puts("reads behind the end"); } free(a); free(b);
	}
	closedir(d); if(check) { if(fatFind(rel, &f) || fatList(&f, count, &m) || m != n) { ++bad; printf("WRONG directory: %s: %d instead of %d\n", rel, m, n); } }
}
int main(int c, char **v) {
	(void)c; FILE *h = fopen(v[1], "rb"); fseek(h, 0, SEEK_END); long n = ftell(h); rewind(h); img = malloc(n); if(fread(img, 1, n, h) != (size_t)n) return 9; fclose(h); sd.sectors = n / 512; strcpy(root, v[2]); srand(3); struct file f;
	u r = fatMount(); if(r) { printf("mount: %s\n", fatText(r)); return 1; }
	walk("", 1); if(fatFind("no such file", &f) != FAT_NOTFOUND || fatFind("README.TXT/x", &f) != FAT_NOTFOUND) { ++bad; puts("finds what is not there"); }
	printf("%d files, %d directories, %ld reads of %.1f sectors: %d wrong\n", files, dirs, reads, (double)sectors / reads, bad);
	for(int k = 0; k < 300; ++k) { hurt = 1 + k % 30; sd.ready = 0; if(!fatMount()) walk("", 0); } puts("300 runs with a damaged card: no crash"); return bad != 0;
}
