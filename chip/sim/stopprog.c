/* Program for stoptest.cpp: works on everything at once (I/O, loads, stores, code, sound) until the bench stops the CPU. CC0. */
typedef unsigned u; typedef volatile unsigned vu;
#define IO(o) (*(vu *)(0xF0000000u + (o)))
#define M(a) (*(vu *)(a))
__asm__(".section .init\n.globl _start\n_start: lui sp, 0x10\n j run\n.text\n");
static u value(u a) { return (a ^ a << 13) * 0x9E3779B1u; }
static void snd(u f, u v) { while(IO(0x80) >> 16 & 1) ; IO(0x80) = f << 4; IO(0x84) = v; }
void run(void) {
	M(0x8000) = 0; IO(0x20) = 1; u r = M(0x8004) | 1, kinds = M(0x8008), x = 0, n = 0;   /* the bench sees 8000 become 0: the CPU runs again */
	snd(0, 0x200000 / 4); snd(1, 0x200400 / 4); snd(2, 0x200000 / 4); snd(3, 0xF000); snd(4, 0); snd(5, 1);
	for(;;) {
		r ^= r << 13; r ^= r >> 17; r ^= r << 5; u a = 0x100000 + (r >> 8 & 0x3FFFC), k = r & 7; if(!(kinds >> k & 1)) k = kinds >> 8 & 7;
		switch(k) {
		case 0: case 1: x ^= IO(0x14) ^ IO(0x18); break;
		case 2: IO(0x20) = 1 | (r >> 12 & 1) << 1; break;
		case 3: case 4: { u v = M(a); if(v != value(a)) { M(0x9004) = a; M(0x9008) = v; M(0x9000) = ++n; } } break;
		case 5: M(a) = value(a); break;
		case 6: __asm__ volatile(".word 0x0000100F"); break;                              /* the code comes from the memory again */
		default: __asm__ volatile(".word 0x0000500F"); break;
		}
		M(0x800C) = x;
	}
}
