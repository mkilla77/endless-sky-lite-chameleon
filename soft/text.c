#include "text.h"
#include <stdarg.h>
/* own drawing, 5 x 7 dots, characters 32-95, one byte per row */
static const u8 font[64][7] = {
	{0,0,0,0,0,0,0}, {4,4,4,4,4,0,4}, {10,10,10,0,0,0,0}, {10,10,31,10,31,10,10}, {4,15,20,14,5,30,4}, {24,25,2,4,8,19,3}, {12,18,20,8,21,18,13}, {4,4,8,0,0,0,0},
	{2,4,8,8,8,4,2}, {8,4,2,2,2,4,8}, {0,4,21,14,21,4,0}, {0,4,4,31,4,4,0}, {0,0,0,0,12,4,8}, {0,0,0,31,0,0,0}, {0,0,0,0,0,12,12}, {0,1,2,4,8,16,0},
	{14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31}, {31,2,4,2,1,17,14}, {2,6,10,18,31,2,2}, {31,16,30,1,1,17,14}, {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8},
	{14,17,17,14,17,17,14}, {14,17,17,15,1,2,12}, {0,12,12,0,12,12,0}, {0,12,12,0,12,4,8}, {2,4,8,16,8,4,2}, {0,0,31,0,31,0,0}, {8,4,2,1,2,4,8}, {14,17,1,2,4,0,4},
	{14,17,1,13,21,21,14}, {14,17,17,17,31,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, {28,18,17,17,17,18,28}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, {14,17,16,23,17,17,15},
	{17,17,17,31,17,17,17}, {14,4,4,4,4,4,14}, {7,2,2,2,2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31}, {17,27,21,21,17,17,17}, {17,17,25,21,19,17,17}, {14,17,17,17,17,17,14},
	{30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10},
	{17,17,10,4,10,17,17}, {17,17,17,10,4,4,4}, {31,1,2,4,8,16,31}, {14,8,8,8,8,8,14}, {0,16,8,4,2,1,0}, {14,2,2,2,2,2,14}, {4,10,17,0,0,0,0}, {0,0,0,0,0,0,31}};
static u fb; static u16 shown[ROWS][COLS]; static int px = -1, py; static u16 under[12][12]; /* shown: character, colour (3 bits per part) */
#define PIX(x, y) (((volatile u16 *)fb)[(y) * 800 + (x)])
void box(int x, int y, int w, int h, u c) { for(int j = y; j < y + h; ++j) for(int i = x; i < x + w; ++i) PIX(i, j) = c; }
void textClear(u screen) { fb = screen; px = -1; for(u i = 0; i < 960000; i += 4) *(vu *)(fb + i) = 0; for(u r = 0; r < ROWS; ++r) for(u c = 0; c < COLS; ++c) shown[r][c] = ' '; }
static u pack(u c) { return (c >> 12 & 7) << 6 | (c >> 7 & 7) << 3 | (c >> 2 & 7); }
void textAt(u r, u c, u colour, const char *s) {
	for(; *s && c < COLS && r < ROWS; ++s, ++c) {
		u ch = *s; if(ch >= 'a' && ch <= 'z') ch -= 32; if(ch < 32 || ch > 95) ch = ch == '~' ? '-' : '?'; u16 v = ch | (ch == 32 ? 0 : pack(colour) << 7); if(shown[r][c] == v) continue; shown[r][c] = v;
		int x = 4 + c * 12, y = 4 + r * 16; if(px >= 0 && x < px + 12 && x + 10 > px && y < py + 12 && y + 14 > py) pointer(-1, 0);
		for(int j = 0; j < 7; ++j) { u b = font[ch - 32][j]; for(int i = 0; i < 5; ++i) { u p = b >> (4 - i) & 1 ? colour * 0x10001u : 0; *(volatile u16 *)&PIX(x + 2 * i, y + 2 * j) = p; PIX(x + 2 * i + 1, y + 2 * j) = p; PIX(x + 2 * i, y + 2 * j + 1) = p; PIX(x + 2 * i + 1, y + 2 * j + 1) = p; } }
	}
}
void textLine(u r, u colour, const char *s) { char b[COLS + 1]; u i = 0; for(; i < COLS && s[i]; ++i) b[i] = s[i]; for(; i < COLS; ++i) b[i] = ' '; b[i] = 0; textAt(r, 0, colour, b); }
void pointer(int x, int y) {
	if(px >= 0) for(int j = 0; j < 12; ++j) for(int i = 0; i < 12; ++i) PIX(px + i, py + j) = under[j][i];
	px = x; py = y; if(x < 0) return; if(px > 788) px = 788; if(py < 0) py = 0; if(py > 588) py = 588;
	for(int j = 0; j < 12; ++j) for(int i = 0; i < 12; ++i) { under[j][i] = PIX(px + i, py + j); if(i <= j && i + j < 14) PIX(px + i, py + j) = i == 0 || i == j || i + j == 13 ? 0 : 0x7FFF; }
}
char *say(char *o, const char *f, ...) {
	va_list a; va_start(a, f);
	for(; *f; ++f) {
		if(*f != '%' || f[1] == '%') { f += *f == '%'; *o++ = *f; continue; }
		char pad = ' ', t[12]; u w = 0, n = 0; if(*++f == '0') { pad = '0'; ++f; } while(*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
		if(*f == 's') { const char *s = va_arg(a, const char *); while(*s) { *o++ = *s++; if(w) --w; } while(w) { *o++ = ' '; --w; } continue; }
		if(*f == 'c') { *o++ = va_arg(a, int); continue; }
		u v = va_arg(a, u), neg = 0; if(*f == 'd' && (int)v < 0) { neg = 1; v = -v; }
		if(*f == 'f') { v = (v + 5) / 10; for(; n < 2; v /= 10) t[n++] = '0' + v % 10; t[n++] = '.'; }
		do { u d = *f == 'x' ? v & 15 : v % 10; t[n++] = d < 10 ? '0' + d : 'A' - 10 + d; v = *f == 'x' ? v >> 4 : v / 10; } while(v);
		if(neg) t[n++] = '-'; while(w > n) { *o++ = pad; --w; } while(n) *o++ = t[--n];
	}
	*o = 0; va_end(a); return o;
}
