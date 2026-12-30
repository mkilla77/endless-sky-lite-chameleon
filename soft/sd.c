/* SD card over SPI; reading only, but for the part at the end that needs SD_WRITE (SD Physical Layer Simplified Specification, SPI mode). The blocks themselves are fetched by the chip's copy unit
 * (chip/rtl/spi.sv), which also checks their CRC. CC0. */
#include "sd.h"
struct card sd; u sdDivider = 1;
const char *const sdText[] = {"OK", "NO CARD", "CARD DOES NOT TAKE 3.3 V", "CARD DOES NOT GET READY", "CARD REFUSES A COMMAND", "CARD DOES NOT ANSWER IN TIME", "CARD REPORTS A READ ERROR", "WRONG CHECKSUM", "BAD ADDRESS", "CARD REPORTS A WRITE ERROR", "THIS IS ANOTHER CARD", "THE CARD HAS CRASHED"};
static u lost;                                    /* the card has to be started again before anything else */
static u at, to_, left, part, err, t0;            /* the running transfer: next address, blocks not yet given to the copy unit, blocks given to it */
static void control(u v) { IO(0x48) = v; while(IO(0x48) & 1) ; }
static void selected(u on) { control(sdDivider | on << 8); }
static u byte(u v) { IO(0x44) = v; while(IO(0x48) & 1) ; return IO(0x40) & 255; }
static u crc7(u c, u v) { for(u i = 0; i < 8; ++i) { u x = (c >> 6 ^ v >> 7) & 1; c = (c << 1 & 127) ^ (x ? 9 : 0); v = v << 1 & 255; } return c; }
static u command(u n, u arg) { /* returns the card's first answer, 255 = none */
	u c = 0, r; byte(255); c = crc7(c, 64 | n); byte(64 | n);
	for(int s = 24; s >= 0; s -= 8) { c = crc7(c, arg >> s & 255); byte(arg >> s & 255); }
	byte(c << 1 | 1); if(n == 12) byte(255); /* a byte that means nothing comes first */
	for(u i = 0; i < 10; ++i) if(!((r = byte(255)) & 128)) return r;
	return 255;
}
static u calm(u us) { u t = now(); while(byte(255) != 255) if(now() - t > us) return SD_TIMEOUT; return SD_OK; } /* the card holds the line low while it is busy */
static u registers(u n, u8 *p) { /* CSD and CID come as a block of 16 bytes */
	if(command(n, 0)) return SD_REFUSED;
	u t = now(), v, c = 0; while((v = byte(255)) == 255) if(now() - t > 200000) return SD_TIMEOUT;
	if(v != 0xFE) return SD_BADTOKEN;
	for(u i = 0; i < 18; ++i) { v = byte(255); if(i < 16) p[i] = v; for(u k = 0; k < 8; ++k) { u x = (c >> 15 ^ v >> 7) & 1; c = (c << 1 & 0xFFFF) ^ (x ? 0x1021 : 0); v <<= 1; } }
	return c ? SD_CRC : SD_OK;
}
static u start(void) {
	u i, r, t, old = 0, v;
	control(124); for(i = 0; i < 12; ++i) byte(255);           /* 400 kHz; 96 clocks with the card not selected */
	control(124 | 256); byte(255); byte(255); calm(1000000);     /* never in the middle of a write: that can destroy what the card holds */
	byte(64 | 12); for(i = 0; i < 4; ++i) byte(0); byte(0x61); for(i = 0; i < 530; ++i) byte(255); /* a card that was reading when the program was stopped ends its block */
	for(i = 0; ; ++i) { control(124); byte(255); control(124 | 256); if((r = command(0, 0)) == 1) break; if(i == 9) return SD_NONE; }
	if((r = command(8, 0x1AA)) & 4) old = 1; else { for(v = 0, i = 0; i < 4; ++i) v = v << 8 | byte(255); if(r != 1 || (v & 0xFFF) != 0x1AA) return SD_VOLTAGE; }
	command(59, 1);                                              /* from now on the card checks the commands' checksums too */
	for(t = now(); ; ) { command(55, 0); if(!(r = command(41, old ? 0 : 1u << 30))) break; if(r & 4 || now() - t > 1500000) return SD_NOTREADY; }
	if(command(58, 0)) return SD_REFUSED;
	for(v = 0, i = 0; i < 4; ++i) v = v << 8 | byte(255);
	sd.high = !old && v >> 30 & 1; if(!sd.high && command(16, 512)) return SD_REFUSED;
	if((r = registers(9, sd.csd)) || (r = registers(10, sd.cid))) return r;
	const u8 *c = sd.csd;
	if(c[0] >> 6) sd.sectors = (((c[7] & 63u) << 16 | c[8] << 8 | c[9]) + 1) << 10;
	else sd.sectors = (((c[6] & 3u) << 10 | c[7] << 2 | c[8] >> 6) + 1) << (((c[9] & 3) << 1 | c[10] >> 7) + 2 + (c[5] & 15) - 9);
	return SD_OK;
}
u sdInit(void) { sd.ready = sd.retries = sd.worst = sd.again = sd.slips = lost = left = part = 0; u r = start(); sd.lastError = r; sd.ready = !r; selected(0); byte(255); return r; }

/* The card has lost its state (a dip of its supply, a write that was too much for it, or it was taken out): once more from CMD0 on. Only the same card counts. */
static u revive(void) {
	u8 cid[16]; u i, r = SD_NONE; const u high = sd.high, all = sd.sectors; for(i = 0; i < 16; ++i) cid[i] = sd.cid[i];
	++sd.again; left = part = 0;
	/* While the card is still writing it is left alone, however long that takes. By the rules a write ends after 0.25 s; it gets 3 s, afterwards only a short look each time. */
	selected(1); byte(255); byte(255); r = calm(lost == SD_TIMEOUT ? 50000 : 3000000); selected(0); byte(255); if(r) return lost = r;
	r = SD_NONE;
	for(i = 0; i < 5 && (r = start()) == SD_NONE; ++i) { u t = now(); while(now() - t < 20000) ; }
	if(!r) { if(all != sd.sectors) r = SD_OTHER; for(i = 0; i < 16; ++i) if(cid[i] != sd.cid[i]) r = SD_OTHER; }
	/* A card whose own controller has crashed (seen on the board on 2026-12-30, board/sdprobe) starts too, but with a made-up serial number and size, and it knows no command to read. Only its supply helps: taken out and put in again. */
	if(r == SD_OTHER) { u t = now(), v = command(17, 0); if(!(v & 128) && v & 4) r = SD_CRASHED; else if(!v) { while((v = byte(255)) == 255 && now() - t < 300000) ; if(v == 0xFE) for(i = 0; i < 514; ++i) byte(255); } }
	for(i = 0; i < 16; ++i) sd.cid[i] = cid[i];
	sd.high = high; sd.sectors = all; selected(0); byte(255); return lost = r;
}
#ifdef SD_WRITE
static struct { u first, count; } area[65]; static u areas;
void sdForbid(void) { areas = 0; }
void sdTake(void) { if(areas) --areas; }
#else
static void sdForbid(void) {}
#endif

static void give(void) { u n = left < 127 ? left : 127; part = n; left -= n; IO(0x54) = to_ | n << 25; to_ += n * 512; t0 = now(); }
u sdStart(u sector, void *to, u count) {
	err = SD_OK; left = part = 0; if(!sd.ready) return err = SD_NONE; if(lost) return err = SD_REFUSED;
	if((u)to & 3 || !count || sector + count > sd.sectors || sector + count < sector) return err = SD_ADDRESS;
	selected(1); if(command(18, sd.high ? sector : sector * 512)) { selected(0); return err = SD_REFUSED; }
	at = sector; to_ = (u)to; left = count; give(); return SD_OK;
}
u sdBusy(void) { /* blocks still to come; 0 = ended, well or not */
	static u seen; u s = IO(0x54), n = s & 127;
	if(n != seen || !part) { u t = now(); if(part && t - t0 > sd.worst) sd.worst = t - t0; seen = n; t0 = t; }
	if(s >> 8 & 3) { err = s >> 9 & 1 ? SD_CRC : SD_BADTOKEN; part = left = 0; return 0; }
	if(s >> 7 & 1) { if(now() - t0 > 500000) { err = SD_TIMEOUT; part = left = 0; return 0; } return n + left; }
	part = 0; if(left) { give(); return left + part; } return 0;
}
u sdEnd(void) {
	while(sdBusy()) ;
	if(err != SD_ADDRESS && err != SD_NONE && err != SD_REFUSED) { selected(1); command(12, 0); calm(500000); }
	selected(0); byte(255); fence(); if(err) sd.lastError = err; return err;
}
u sdRead(u sector, void *to, u count) {
	u r = SD_OK, again = 0; const u test = sdDivider >> 9; /* the margin test wants to see the errors */
	for(u i = 0; i < (test ? 2 : 6); ++i) {
		if(i) ++sd.retries; if(i > 1 && !test && r != SD_NONE && sdDivider < 4) ++sdDivider; /* slower after errors, but not because the card was gone */
		if(!test && sd.ready && (lost || (i && r != SD_CRC && (r == SD_REFUSED || i > 1) && again < 2))) { /* it may have been out: nothing may be written until the file has been found again */
			sdForbid(); if((r = revive())) { if(again++ || r >= SD_OTHER) break; continue; } ++again;
		}
		if(!(r = sdStart(sector, to, count))) r = sdEnd(); if(!r || r == SD_NONE || r == SD_ADDRESS) break;
	}
	if(r) sd.lastError = r; return r;
}

#ifdef SD_WRITE
static u said, taken; /* the card's last answer to a block or command; it has taken a write command: it was there and awake a moment ago */
u sdAllow(u first, u count) { if(!sd.ready || areas == 65 || !first || !count || first + count < first || first + count > sd.sectors) return SD_ADDRESS; area[areas].first = first; area[areas++].count = count; return SD_OK; }
static u put(u token, const u8 *p) { /* one block with its checksum; the card says whether it took it, then it is busy */
	static u16 t[256]; u c = 0, r, k = 0;
	if(!t[1]) for(u i = 0; i < 256; ++i) { u v = i << 8; for(u j = 0; j < 8; ++j) v = v << 1 ^ (v >> 15 & 1 ? 0x11021 : 0); t[i] = v; }
	byte(token);
	for(u i = 0; i < 512; i += 4) {
		IO(0x40) = (u)p[i] << 24 | p[i + 1] << 16 | p[i + 2] << 8 | p[i + 3]; /* sent while the checksum goes on */
		for(u j = 0; j < 4; ++j) c = (c << 8 ^ t[(c >> 8 ^ p[i + j]) & 255]) & 0xFFFF;
		while(IO(0x48) & 1) ;
	}
	byte(c >> 8); byte(c & 255); while((r = byte(255)) == 255 && ++k < 16) ;
	said = r;
	if((r & 31) != 5) return (r & 31) == 11 ? SD_CRC : r == 255 ? SD_TIMEOUT : SD_WRITEERROR;
	return calm(1000000);
}
static u writeOnce(u sector, const u8 *p, u count) {
	u r, a = 0, b = 0, i = 0, stage = 0; const u t = now(); said = 0; selected(1);
	if(!(r = calm(500000))) {
		stage = 1; if((said = command(count > 1 ? 25 : 24, sd.high ? sector : sector * 512))) r = SD_REFUSED;
		else {
			taken = 1; stage = 2; byte(255); for(; i < count && !(r = put(count > 1 ? 0xFC : 0xFE, p)); ++i) p += 512;
			if(!r) stage = 3;
			if(r != SD_TIMEOUT || (said & 31) != 5) { /* else it has taken the block and is still busy with it: nothing may be sent */
				if(count > 1) { if(!r) byte(0xFD); else if(!calm(1000000)) command(12, 0); byte(255); } /* a card is busy after a block it has refused, too: no command until it is ready */
				if((a = calm(1000000))) { if(!r) r = a; a = 0; }
				else { a = command(13, 0); b = byte(255); if(!r && (a | b)) r = SD_WRITEERROR; } /* what the card found out later */
			}
		}
	}
	selected(0); byte(255);
	if(r) { if(sd.slips < 4) sd.slip[sd.slips] = (struct slip){r, stage, i, count, said, a << 8 | b, now() - t}; ++sd.slips; }
	return r;
}
u sdWrite(u sector, const void *from, u count) {
	u i, k, r = SD_ADDRESS; const u was = sdDivider; if(!sd.ready) return SD_NONE;
	for(i = 0; i < areas; ++i) if(sector >= area[i].first && count && count <= area[i].count && sector - area[i].first <= area[i].count - count) break;
	if(i == areas || lost) return SD_ADDRESS;
	for(i = taken = 0; i < 4 && r; ++i) {
		if(i) { /* the card was awake when this began, so it cannot have been anywhere else: the areas still count */
			++sd.retries; sdDivider = i == 1 ? was : 3; if((r = revive())) { if(!taken || r >= SD_OTHER) break; continue; } if(!taken) { r = SD_REFUSED; break; }
		}
		if(i < 3) r = writeOnce(sector, from, count); else for(k = r = 0; k < count && !r; ++k) for(u j = 0; j < 3 && (!j || (r && !(r = revive()))); ++j) if(!(r = writeOnce(sector + k, (const u8 *)from + k * 512, 1))) break;
	}
	if(lost || !taken) sdForbid();
	sdDivider = was; if(r) sd.lastError = r; return r;
}
#endif
