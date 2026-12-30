/* The kit's menu on the screen: everything of step 3c can be tried without a PC. Files on the card: folder ESLITE, made by board/mkcard.py. CC0. */
#include "kit.h"
#define WHITE 0x7FFF
#define GREY 0x3DEF
#define GREEN 0x2BEA
#define YELLOW 0x7FE6
#define RED 0x7D08
#define BLUE 0x3EBF
#define WORK (LOGS - SOUNDS)
#define LOGROW 25
#define LOGROWS 11
char results[LOGROWS][COLS + 2]; static char line[128]; static u seen[2], ready, logRow;
static void news(u colour, const char *s) { if(logRow == LOGROWS) { for(u i = 0; i < LOGROWS; ++i) textLine(LOGROW + i, 0, ""); logRow = 0; } u i = 0; for(; s[i] && i < COLS; ++i) results[logRow][i] = s[i]; results[logRow][i] = '\n'; results[logRow][i + 1] = 0; textLine(LOGROW + logRow++, colour, s); }
u hurry = 1000; static void wait(u ms) { u t = now(); while(now() - t < ms * hurry) ; } /* the simulation takes a smaller number */

static void card(u again) {
	if(again) sd.ready = 0; u r = fatMount();
	if(!sd.ready) say(line, "SD CARD: %s", fatText(r));
	else { char *p = say(line, "SD CARD: "); for(u i = 3; i < 8; ++i) p = say(p, "%c", sd.cid[i] ? sd.cid[i] : ' '); p = say(p, ", %u MB, %s", sd.sectors >> 11, sd.high ? "SDHC/SDXC" : "OLD KIND"); if(!r) say(p, ", FAT32, CLUSTERS OF %u KB", fat.per / 2 ? fat.per / 2 : 1); }
	textLine(5, sd.ready ? GREEN : YELLOW, line); struct file f; if(!r) r = fatFind("ESLITE", &f);
	textLine(6, r ? YELLOW : GREEN, r == FAT_NOTFOUND ? "THE FOLDER ESLITE IS MISSING" : r && sd.ready ? fatText(r) : r ? "" : "FOLDER ESLITE FOUND");
}

/* ---- the game from the card. Header of a .GAM file: 1024 bytes */
struct game { u magic, blocks, gp, a0, pc, heap, hwRun, marks, steps, hash, fill_[6]; char title[64]; struct { u at, len, pos, sum; } b[8]; u rest[64]; u mark[64][2]; };
static struct game game;
static u bring(struct file *f, u from, u to, u len) { /* loads with a progress line */
	u r = 0; for(u n = 0; n < len && !r; n += 1 << 20) { u k = len - n < 1 << 20 ? len - n : 1 << 20; if(!(n >> 20 & 3)) { say(line, "  LOADING %u OF %u MB", n >> 20, len >> 20); textLine(36, GREY, line); } r = fatRead(f, from + n, (void *)(to + n), k); }
	textLine(36, 0, ""); return r;
}
static void battle(const char *path) {
	struct file f; u r = fatFind(path, &f), t = now(), total = 0; if(!r) r = fatRead(&f, 0, &game, sizeof(game)); if(r) { say(line, "%s: %s", path, fatText(r)); news(RED, line); return; }
	if(game.magic != 0x31475345 || game.blocks > 8 || game.marks > 63) { news(RED, "NOT A GAME FILE OF THIS VERSION"); return; }
	news(WHITE, game.title); logRow = LOGROWS; /* a fresh page afterwards */
	for(u i = 0; i < game.blocks; ++i) { u a = game.b[i].at, n = game.b[i].len; if((a | n) & 3 || a < 0x10000 || n > 0x2000000 - a || (a < SCREEN2 + 960000 && a + n > WORK)) { news(RED, "BAD ADDRESS IN THE FILE"); return; } if((r = bring(&f, game.b[i].pos, a, n))) { news(RED, fatText(r)); return; } total += n; }
	t = now() - t; u bad = 0; for(u i = 0; i < game.blocks; ++i) bad += sum(game.b[i].at, game.b[i].len, ~0u) != game.b[i].sum; if(bad) { news(RED, "THE DATA IN MEMORY ARE NOT THOSE OF THE FILE"); return; }
	for(u i = 0; i < 128; ++i) ((vu *)(LOGS + OUTSIZE + 0x1000))[i] = ((u *)game.mark)[i];
	struct sound s; u music = !sndWav("ESLITE/SOUND/ENGINE~.WAV", WORK, SOUNDS, &s); if(music) { sndPlay(0, &s, 0, 90, 40); sndPlay(1, &s, s.rate * 3 / 4, 40, 90); }
	inputStop(); play(game.gp, 0xE000, game.a0, game.pc, 0, game.heap, game.hwRun); inputResume(); sndStop(0); sndStop(1);
	while(IO(4) & 1) ; textClear(SCREEN); IO(0xC) = SCREEN; logRow = 0; menuStart(); news(WHITE, game.title);
	say(line, "LOADED %u MB IN %f S = %f MB/S, CHECKSUMS RIGHT", total >> 20, t / 1000, (u)((u64)total * 1000 / t)); news(GREEN, line);
	/* game state: all lines that begin with "S " */
	u h = 0x811C9DC5, n = 0, take = 0, start = 1; for(u i = 0; i < g.outN; ++i) { u c = *(u8 *)(LOGS + i); if(start) take = c == 'S' && *(u8 *)(LOGS + i + 1) == ' '; if(take) h = (h ^ c) * 0x01000193; if((start = c == '\n') && take) ++n; }
	u ok = n == game.steps && h == game.hash && !g.code; say(line, "GAME STATE: %u OF %u STEPS%s", n, game.steps, ok ? ", ALL AS ON THE PC" : ", NOT AS ON THE PC"); news(ok ? GREEN : RED, line);
	u first = 0, last = 0, pics = 0, from = 0, worst = 0; const u *m = (const u *)(LOGS + OUTSIZE + 0x2000); /* mark 13 ends a picture; the CPU's work begins at the mark after it */
	for(u i = 0; i < g.markN; ++i, m += 4) { if(m[0] == 13) { if(pics++) { if(m[1] - from > worst) worst = m[1] - from; } else first = m[1]; last = m[1]; } else if(i && m[-4] == 13) from = m[1]; }
	if(pics > 1) { say(line, "%f PICTURES PER SECOND, CPU AT MOST %f MS EACH%s", (u)((u64)(pics - 1) * 100000000000ull / (last - first)), worst / 100, music ? ", WITH SOUND" : ""); news(GREEN, line); }
	if(music && g.brk > WORK) news(YELLOW, "THE GAME'S MEMORY HAS REACHED THE SOUNDS");
}

/* ---- the card's speed */
static u work(u *k) { struct found f = {0, 0, 0, 0, 0}; fill(WORK, WORK + 0x8000, 5, ++*k); fence(); compare(WORK, WORK + 0x8000, 5, *k, &f); return f.errors; }
u background(u sector, u count, u to, u list, vu *r) {
	u n = 0, m = 0, k = 7, errors = 0, t = now(), base, e; while((base = now() - t) < 20000) { errors += work(&k); ++n; }
	if((e = sdStart(sector, (void *)to, count))) return e;
	t = now(); while(sdBusy()) { if(list && !(IO(4) & 1)) { IO(8) = SCREEN2; IO(4) = list; } errors += work(&k); ++m; } e = sdEnd(); t = now() - t; while(IO(4) & 1) ;
	r[0] = t; r[1] = (u)((u64)m * base * 1000 / ((u64)n * t)); r[2] = errors; r[3] = e ? 0 : sum(to, count * 512, ~0u); return e; /* time; the CPU's own speed meanwhile, 1000 = as without the card */
}
static void speed(void) {
	struct file f; u r = fatFind("ESLITE/F10A.GAM", &f), n = 8 << 20, v[4]; if(!r && f.size < n) n = f.size & ~511u; const u keep = sdDivider; u was = sd.retries, h = 0; if(r) { news(RED, fatText(r)); return; }
	for(u i = 0; i < 5 && !r; ++i) { static const u d[5] = {1, 1, 1 | 512, 2, 3}; sdDivider = d[i]; r = bring(&f, 0, 0x100000, 512); u t = now(); if(!r) r = fatRead(&f, 0, (void *)0x100000, n); t = now() - t; if(!i) { h = r ? 0 : sum(0x100000, n, ~0u); continue; } /* the first round only gives the checksum */
		u same = !r && sum(0x100000, n, ~0u) == h; const char *m = i < 3 ? "25  " : i == 3 ? "16.7" : "12.5", *x = i == 2 ? ", 10 NS LESS TIME" : "";
		if(r) say(line, "%s MHZ%s: %s", m, x, fatText(r)); else say(line, "%s MHZ%s: %f MB/S, %s, REPEATED %u", m, x, (u)((u64)n * 1000 / t), same ? "RIGHT" : "WRONG DATA", sd.retries - was); news(same ? GREEN : i == 2 ? YELLOW : RED, line); was = sd.retries; if(i == 2) r = 0; }
	sdDivider = keep; if(r) return; u at = fat.data + (f.first - 2) * fat.per; if(n > 2 << 20) n = 2 << 20; r = background(at, n >> 9, 0x100000, 0, v); /* the first clusters of a file on a fresh card follow each other */
	say(line, "IN THE BACKGROUND: %f MB/S, THE CPU KEEPS %u.%u %% OF ITS SPEED", (u)((u64)n * 1000 / v[0]), v[1] / 10, v[1] % 10); news(r || v[2] ? RED : GREEN, r ? fatText(r) : line);
	say(line, "LONGEST WAIT FOR THE CARD: %f MS", sd.worst); news(WHITE, line);
}

/* ---- sound */
static void sound(void) {
	struct sound s, w; sndSine(WORK, &s, 16000); for(u i = 0; i < 16; ++i) sndStop(i);
	for(u i = 0; i < 3; ++i) { news(WHITE, i == 0 ? "A CLEAN TONE, LEFT" : i == 1 ? "THE SAME, RIGHT" : "THE SAME, BOTH SIDES"); sndPlay(0, &s, 432000, i != 1 ? 180 : 0, i ? 180 : 0); wait(1200); sndStop(0); wait(150); } /* 432000 / 1024 = 422 Hz */
	news(WHITE, "16 VOICES, FIRST ALONE, THEN WHILE THE CARD IS READ"); static const u16 tune[16] = {131, 165, 196, 262, 330, 392, 523, 659, 132, 166, 197, 263, 331, 393, 524, 660};
	for(u i = 0; i < 16; ++i) { sndPlay(i, &s, tune[i] * 1024, i < 8 ? 28 : 6, i < 8 ? 6 : 28); wait(90); } wait(800);
	struct file f; if(!fatFind("ESLITE/F10A.GAM", &f)) for(u k = 0; k < 4 && !fatRead(&f, 0, (void *)0x100000, f.size < 2 << 20 ? f.size : 2 << 20); ++k) ; else wait(1500);
	for(u i = 0; i < 16; ++i) sndStop(i); wait(200);
	static const char *const n[3] = {"ESLITE/SOUND/LASER.WAV", "ESLITE/SOUND/EXPLODE.WAV", "ESLITE/SOUND/ENGINE~.WAV"};
	for(u k = 0; k < 3; ++k) {
		u r = sndWav(n[k], 0x100000, 1 << 20, &w); say(line, "%s: %s", n[k] + 13, r == 100 ? "NOT A 16-BIT MONO WAV FILE" : r ? fatText(r) : "FROM THE CARD"); news(r ? RED : WHITE, line); if(r) continue; 
		if(k == 0) for(u i = 0; i < 6; ++i) { sndPlay(i, &w, w.rate * (8 + i) / 8, 40 * (5 - i), 40 * i); wait(170); } else if(k == 1) { sndPlay(6, &w, 0, 160, 160); wait(1600); } else { for(u i = 0; i < 40; ++i) { sndPlay(7, &w, w.rate * (40 + i) / 60, 110, 110); wait(60); } sndStop(7); }
	}
	say(line, "SOUND TEST ENDED, CHANNELS STILL PLAYING: %u", __builtin_popcount(sndPlaying())); news(WHITE, line);
}
static void memory(void) {
	static const char *const n[6] = {"ADDRESS", "ADDRESS INVERTED", "NEIGHBOURS", "ALL LINES", "ONE LINE", "NOISE"}; struct found f = {0, 0, 0, 0, 0}; news(WHITE, "MEMORY TEST, ABOUT 30 MB, SIX PATTERNS (10 SECONDS)");
	for(u i = 0; i < 6; ++i) { textLine(36, GREY, n[i]); fill(0x10000, LOGS, i, i * 0x5A17); fence(); compare(0x10000, LOGS, i, i * 0x5A17, &f); } textLine(36, 0, "");
	say(line, f.errors ? "%u ERRORS, THE FIRST AT %07x: %08x INSTEAD OF %08x" : "NO ERROR", f.errors, f.addr, f.got, f.want); news(f.errors ? RED : GREEN, line);
}

/* ---- input devices: all of them, all the time */
static const char names[64][4] = {"DEL", "RET", "C-R", "F7", "F1", "F3", "F5", "C-D", "3", "W", "A", "4", "Z", "S", "E", "LSH", "5", "R", "D", "6", "C", "F", "T", "X", "7", "Y", "G", "8", "B", "H", "U", "V", "9", "I", "J", "0", "M", "K", "O", "N", "+", "P", "L", "-", ".", ":", "@", ",", "PND", "*", ";", "HOM", "RSH", "=", "UP", "/", "1", "LFT", "CTL", "2", "SPC", "C=", "Q", "STP"};
static void devices(void) {
	static const char *const way[7] = {"UP", "DOWN", "LEFT", "RIGHT", "FIRE", "FIRE 2", "FIRE 3"}; static u8 used[4];
	for(u j = 0; j < 4; ++j) { u v = joystick(j); used[j] |= v; for(u i = 0; i < 7; ++i) textAt(9 + j, 12 + i * 7 - (i > 5) * 0, v >> i & 1 ? WHITE : used[j] >> i & 1 ? GREEN : GREY, way[i]); }
	for(u i = 0; i < 64; ++i) { u bit = (i >> 3) + (i & 7) * 8, down = ~IO(0x28 + 4 * (bit >> 5)) >> (bit & 31) & 1; if(down) seen[i >> 5] |= 1u << (i & 31); textAt(15 + (i >> 4), (i & 15) * 4, down ? WHITE : seen[i >> 5] >> (i & 31) & 1 ? GREEN : GREY, names[i]); }
	u b = IO(0x30); static u bs; bs |= ~b & 7; textAt(20, 0, ~b & 1 ? WHITE : bs & 1 ? GREEN : GREY, "LEFT BUTTON"); textAt(20, 14, ~b & 2 ? WHITE : bs & 2 ? GREEN : GREY, "MIDDLE BUTTON"); textAt(20, 30, ~b & 4 ? WHITE : bs & 4 ? GREEN : GREY, "RESTORE KEY"); say(line, "DOCK %u  CARD SWITCH %u", b >> 3 & 1, b >> 4 & 1); textAt(20, 44, GREY, line);
	say(line, "PS/2 KEYBOARD: %u BYTES, LAST %02x %02x %02x %02x", in.keyBytes, in.lastKey[3], in.lastKey[2], in.lastKey[1], in.lastKey[0]); textLine(21, in.keyBytes ? GREEN : GREY, line);
	if(in.mouse) say(line, "PS/2 MOUSE%s: X %u Y %u, BUTTONS %c%c%c, WHEEL %d", in.mouse == 2 ? " WITH WHEEL" : "", in.x, in.y, in.buttons & 1 ? 'L' : '-', in.buttons & 4 ? 'M' : '-', in.buttons & 2 ? 'R' : '-', in.wheel); else say(line, "PS/2 MOUSE: NONE FOUND"); textLine(22, in.mouse ? GREEN : GREY, line);
}
void menuStart(void) {
	textClear(SCREEN); IO(0xC) = SCREEN; logRow = 0; say(line, "ES-LITE CORE TEST, CORE %08x", IO(0x58)); textAt(0, 0, BLUE, line);
	textAt(2, 0, WHITE, "1 BATTLE WITH 10 SHIPS   2 SOL WITH 24 SHIPS   3 QUIET FLIGHT"); textAt(3, 0, WHITE, "4 SPEED OF THE CARD   5 SOUND   6 MEMORY TEST   7 CARD AGAIN");
	textAt(8, 0, BLUE, "INPUT DEVICES (GREEN = SEEN, WHITE = PRESSED NOW)"); for(u j = 0; j < 4; ++j) { say(line, "JOYSTICK %u", j + 1); textAt(9 + j, 0, WHITE, line); } textAt(14, 0, WHITE, "C64 KEYBOARD"); textAt(24, 0, BLUE, "RESULTS");
	card(0); if(!ready) { inputStart(); ready = 1; }
}
void menuTick(void) {
	static int ox = -1, oy; static u old; u k = inputKey(), b = in.buttons;
	if(b & 1 & ~old) { const u row = (in.y - 4) / 16, col = (in.x - 4) / 12; if(row == 2) k = col < 24 ? '1' : col < 46 ? '2' : '3'; if(row == 3) k = col < 21 ? '4' : col < 31 ? '5' : col < 47 ? '6' : '7'; } old = b;
	if(k >= '1' && k <= '7') { ox = -1; menuDo(k); }
	devices(); if(in.mouse && (in.x != ox || in.y != oy)) { pointer(in.x, in.y); ox = in.x; oy = in.y; }
}
u menuDo(u k) { /* returns the number of lines in results */
		pointer(-1, 0); if(logRow > 5) logRow = LOGROWS;
		switch(k) { case '1': battle("ESLITE/F10A.GAM"); break; case '2': battle("ESLITE/SOLA.GAM"); break; case '3': battle("ESLITE/IDLE.GAM"); break; case '4': speed(); break; case '5': sound(); break; case '6': memory(); break; case '7': card(1); }
		return logRow;
}
