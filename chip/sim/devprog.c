/* Test program for the small devices (devtest.cpp sends it over the USB link; the boot ROM starts it). Results go to 0x20000. CC0. */
typedef unsigned u; typedef volatile unsigned vu;
#define IO(o) (*(vu *)(0xF0000000u + (o)))
static vu *const res = (vu *)0x20000; static short *const wave = (short *)0x40000;
static void snd(u ch, u field, u v) { while(IO(0x80) >> 16 & 1) ; IO(0x80) = ch | field << 4; IO(0x84) = v; }
static void fence(void) { __asm__ volatile(".word 0x0000500F"); }
void run(void) {
	u t0 = IO(0x14), i; res[1] = IO(0);
	IO(0x48) = 1 | 1 << 8; IO(0x40) = 0xA5C31E77; while(IO(0x48) & 1) ; res[2] = IO(0x40);
	IO(0x44) = 0x9B; while(IO(0x48) & 1) ; res[3] = IO(0x40) & 255;
	res[4] = IO(0x24); res[5] = IO(0x28); res[6] = IO(0x2C); res[7] = IO(0x30);
	res[8] = 0; for(i = 0; i < 3; ) { u k = IO(0x34); if(k & 256) { res[9 + i++] = k; } if(IO(0x14) - t0 > 20000) break; }
	res[12] = IO(0x38);
	IO(0x4C) = 100; IO(0x1C); t0 = IO(0x14); for(i = 0; i < 5; ) if(IO(0x1C) & 8) ++i; res[13] = IO(0x14) - t0; IO(0x4C) = 0;
	{ u c = IO(0x18), m = IO(0x14); while(IO(0x14) - m < 50) ; res[14] = IO(0x18) - c; }
	/* sound: channel 3 a constant level (32 samples in a loop), channel 5 a short sound that ends */
	for(i = 0; i < 32; ++i) wave[i] = 16000; for(i = 0; i < 48; ++i) wave[64 + i] = 8000;
	for(i = 0; i < 4096; ++i) ((vu *)0x80000)[i * 4] = i; /* pushes the samples out of the store buffer */
	snd(3, 0, 0x40000 / 4); snd(3, 1, 0x40040 / 4); snd(3, 2, 0x40000 / 4); snd(3, 3, 0x1000); snd(3, 4, 256 | 64 << 16); snd(3, 5, 1);
	snd(5, 0, 0x40080 / 4); snd(5, 1, 0x400E0 / 4); snd(5, 2, 0); snd(5, 3, 0x2000); snd(5, 4, 128 | 256 << 16); snd(5, 5, 1);
	while(IO(0x80) >> 16 & 1) ; res[15] = IO(0x80); res[8] = 1; /* both play */
	t0 = IO(0x14); while(IO(0x14) - t0 < 3000) ; res[16] = IO(0x80); res[17] = IO(0x1C) & 2;
	fence(); { u s = 0; for(i = 0; i < 4096; ++i) s += ((vu *)0x80000)[i * 4]; res[18] = s; }
	/* all select bits set: only the SD card may be selected. Then the SDRAM clock: 3 steps later, 5 earlier */
	IO(0x48) = 4 | 7 << 8; IO(0x44) = 0x9F; while(IO(0x48) & 1) ; IO(0x48) = 4;
	/* the clock chip: a command that would write to it (12) must leave the chip as one that reads (92); then its registers, twice in a row */
	for(i = 0; i < 2; ++i) { IO(0x48) = 9 | 1 << 10; IO(0x44) = i ? 0x90 : 0x12; while(IO(0x48) & 1) ; IO(0x40) = i ? ~0u : 0; while(IO(0x48) & 1) ; res[24 + i] = IO(0x40); IO(0x48) = 9; }
	for(i = 0; i < 3; ++i) { IO(0x50) = 3; while(IO(0x50) >> 8 & 1) ; } res[21] = IO(0x50); for(i = 0; i < 5; ++i) { IO(0x50) = 1; while(IO(0x50) >> 8 & 1) ; } res[22] = IO(0x50); res[23] = IO(0x58);
	res[19] = IO(0x10); IO(0x20) = 1 | 2 << 1; res[20] = IO(0x20);
	res[0] = 0x600D600D; for(i = 0; i < 4096; ++i) ((vu *)0x90000)[i * 4] = i; for(;;) ;
}
