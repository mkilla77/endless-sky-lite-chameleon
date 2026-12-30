/* The part of the boot program that loads ESLITE.BIN from the root of a FAT32 card and says where it starts. Small and strict: one sector at a time,
 * no long names. The program that is loaded has the full driver (soft/). It only reads.
 *
 * It runs from the ROM, and loads from low addresses go to the SDRAM: so no constant data and no variables outside the stack (build.sh checks it).
 *
 * ESLITE.BIN: a sector with "ESB1", address, length, start address, value for a0, checksum (as in kit.c, over whole words); then the program. CC0. */
typedef unsigned u; typedef unsigned char u8; typedef volatile unsigned vu;
#define IO(o) (*(vu *)(0xF0000000u + (o)))
#define BUF 0xE000u
#define B(o) (*(vu *)(BUF + (o)))
#define SMALL __attribute__((noinline)) static
#define FENCE __asm__ volatile(".word 0x0000500F")
SMALL u byte(u v) { IO(0x44) = v; while(IO(0x48) & 1) ; return IO(0x40) & 255; }
SMALL u command(u n, u arg, u crc) {
	u r, i; byte(255); byte(64 | n); for(i = 0; i < 4; ++i) { byte(arg >> 24); arg <<= 8; } byte(crc);
	for(i = 0; i < 10; ++i) if(!((r = byte(255)) & 128)) break;
	return r;
}
SMALL u word(void) { u v = 0, i; for(i = 0; i < 4; ++i) v = v << 8 | byte(255); return v; }
SMALL u read(u s, u to, u shift) { /* one sector; 0 = done. shift: 9 for old cards, which count bytes */
	u tries = 4;
	do {
		IO(0x48) = (5 - tries) | 256; /* 25 MHz, slower with every try */
		if(!command(17, s << shift, 255)) {
			u t = IO(0x14), v; IO(0x54) = to | 1u << 25; while((v = IO(0x54)) >> 7 & 1 && IO(0x14) - t < 500000) ;
			if(!(v >> 7)) { IO(0x48) = 1; byte(255); FENCE; return 0; }
		}
		IO(0x48) = 1; while(IO(0x48) & 1) ; for(u i = 0; i < 600; ++i) byte(255);
	} while(--tries);
	return 1;
}
SMALL u le(u o, u n) { u v = 0; o += n; while(n--) v = v << 8 | *(volatile u8 *)(BUF + --o); return v; }
struct place { u cluster, in, per, fat, data, shift; };
SMALL u next(struct place *p) { /* the next sector of a chain, 0 at its end */
	if(p->in == p->per) { p->in = 0; if(read(p->fat + (p->cluster >> 7), BUF, p->shift)) return 0; p->cluster = B((p->cluster & 127) * 4) & 0x0FFFFFFF; if(p->cluster - 2 >= 0x0FFFFFF5) return 0; }
	return p->data + (p->cluster - 2) * p->per + p->in++;
}
/* returns where the program starts and, in the upper half, its a0; or an error number below 16 */
unsigned long long card(void) {
	struct place p; u i, s, t, v;
	IO(0x48) = 124; for(i = 0; i < 12; ++i) byte(255);
	IO(0x48) = 124 | 256; for(i = 0; i < 530; ++i) byte(255); /* a card that was reading when the program was stopped ends its block */
	for(i = 0; command(0, 0, 0x95) != 1; ) if(++i == 10) return 1;
	v = command(8, 0x1AA, 0x87) & 4 ? 0 : 1u << 30; if(v && (word() & 0xFFF) != 0x1AA) return 2;
	t = IO(0x14); do { command(55, 0, 255); if(IO(0x14) - t > 1500000) return 3; } while(command(41, v, 255));
	if(command(58, 0, 255)) return 4;
	p.shift = word() >> 30 & 1 ? 0 : 9; if(p.shift) command(16, 512, 255);
	s = 0; if(read(0, BUF, p.shift)) return 5;
	if(le(0x52, 4) != 0x33544146) { s = le(0x1C6, 4); if(read(s, BUF, p.shift) || le(0x52, 4) != 0x33544146) return 6; } /* "FAT3"; else the first partition */
	p.per = le(13, 1); p.fat = s + le(14, 2); p.data = p.fat + le(16, 1) * le(36, 4); p.cluster = le(44, 4); p.in = 0;
	for(;;) {
		if(!(s = next(&p))) return 7; if(read(s, BUF, p.shift)) return 5;
		for(i = 0; i < 512; i += 32) if(B(i) == 0x494C5345 && B(i + 4) == 0x20204554 && (B(i + 8) & 0x18FFFFFF) == 0x4E4942) goto found; /* "ESLITE  BIN" */
	}
found:	p.cluster = le(i + 20, 2) << 16 | le(i + 26, 2); p.in = 0;
	if(!(s = next(&p)) || read(s, BUF, p.shift)) return 5;
	u to = B(4), n = B(8), start = B(12), a0 = B(16), want = B(20), h = 0x811C9DC5; if(B(0) != 0x31425345 || to < 0x10000 || to >= 0x1D70000 || n > 0x1D70000 - to || to & 3) return 8;
	for(i = 0; i < n; i += 512) { if(!(s = next(&p)) || read(s, to + i, p.shift)) return 9; }
	for(i = 0; i < n; i += 4) h = (h ^ *(vu *)(to + i)) * 0x01000193u;
	return h != want ? 10 : (unsigned long long)a0 << 32 | start;
}
