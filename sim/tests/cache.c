// Stress test of the data cache: random loads and stores of 1, 2, 4 bytes (and flw/fsw), many of them into a line
// that is just being fetched or into lines that push each other out. The sums must equal QEMU's.
#include <stdint.h>
#include <stdio.h>
static uint8_t mem[256 * 1024] __attribute__((aligned(32)));
static uint32_t x = SEED;
static inline uint32_t rnd(void) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
#define L(p, i) "lw " p ", " i "(%[a])\n"
int main(void)
{
	for(uint32_t i = 0; i < sizeof mem; i += 4) *(uint32_t *)(mem + i) = rnd();
	uint32_t sum = 0; float fs = 0;
	for(int block = 0; block < BLOCKS; ++block)
	{
		for(int i = 0; i < 1000; ++i)
		{
			uint32_t r = rnd();
			// 16 sets, 32 lines each: more than the two ways hold
			uint8_t *p = mem + ((r >> 5 & 31) * 8192 + (r >> 10 & 15) * 32), *q = mem + ((r >> 14 & 31) * 8192 + (r >> 10 & 15) * 32);
			uint32_t a = r & 31, b = r >> 19 & 31, c = r >> 24 & 31;
			switch(r >> 29)
			{
			case 0: { // first word last, then the others in order
				uint32_t t0, t1, t2, t3;
				asm volatile(L("%0", "28") L("%1", "0") L("%2", "4") L("%3", "24") : "=&r"(t0), "=&r"(t1), "=&r"(t2), "=&r"(t3) : [a] "r"(p) : "memory");
				sum = sum * 31 + (t0 ^ t1 * 3 ^ t2 * 5 ^ t3 * 7); break; }
			case 1: { // miss, store into the same line at once, read it back
				uint32_t t0, t1;
				asm volatile("lbu %0, 0(%2)\n sb %4, 0(%3)\n lbu %1, 0(%3)\n" : "=&r"(t0), "=&r"(t1) : "r"(p + a), "r"(p + b), "r"(r) : "memory");
				sum = sum * 31 + t0 * 256 + t1; break; }
			case 2: { // two misses in a row, stores between them
				uint32_t t0, t1;
				asm volatile("lw %0, 0(%2)\n sh %4, 0(%2)\n lw %1, 0(%3)\n sw %0, 0(%3)\n" : "=&r"(t0), "=&r"(t1) : "r"(p + (a & 28)), "r"(q + (b & 28)), "r"(r) : "memory");
				sum = sum * 31 + (t0 ^ t1); break; }
			case 3: { // store before the load that fetches the line
				uint32_t t0, t1;
				asm volatile("sw %4, 0(%2)\n lhu %0, 0(%3)\n lw %1, 0(%2)\n" : "=&r"(t0), "=&r"(t1) : "r"(p + (a & 28)), "r"(p + (b & 30)), "r"(r) : "memory");
				sum = sum * 31 + (t0 ^ t1); break; }
			case 4: { // floats
				uint32_t t0;
				asm volatile("flw ft0, 0(%1)\n fsw ft0, 0(%2)\n lw %0, 0(%2)\n" : "=&r"(t0) : "r"(p + (a & 28)), "r"(q + (c & 28)) : "memory", "ft0");
				sum = sum * 31 + t0; break; }
			case 5: // run of bytes over the line
				for(uint32_t k = 0; k < 8; ++k) sum = sum * 31 + ((volatile uint8_t *)p)[(a + k * 5) & 31];
				break;
			case 6: // many stores to lines that are not cached, then loads
				for(uint32_t k = 0; k < 6; ++k) ((volatile uint8_t *)mem)[((a + k) & 31) * 8192 + (r >> 10 & 15) * 32 + (b + k) % 32] = r >> k;
				sum = sum * 31 + ((volatile uint8_t *)p)[b]; break;
			default: { // an operation in between, then a hit in an older line during the fetch
				uint32_t t0, t1, t2;
				asm volatile("lw %0, 0(%3)\n lw %1, 0(%4)\n nop\n lw %2, 0(%3)\n sb %1, 1(%4)\n" : "=&r"(t0), "=&r"(t1), "=&r"(t2) : "r"(p + (a & 28)), "r"(q + (b & 28)) : "memory");
				sum = sum * 31 + (t0 + t1 * 3 + t2 * 7); break; }
			}
		}
		printf("%d %08lx\n", block, (unsigned long)sum);
	}
	for(uint32_t i = 0; i < sizeof mem; i += 4) sum = sum * 31 + *(uint32_t *)(mem + i);
	printf("memory %08lx\n", (unsigned long)sum); (void)fs;
	return 0;
}
