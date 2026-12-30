// ES-lite port, Stage 3d: what the C library asks for, on the core: files from the card (ESLITE/DATA.PAK), the clock, memory, the log.
// On the PC the same calls go to Linux (syscalls.c).
#ifdef ES_HW
#include "PortStore.h"

#include "hwmap.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" {
#include "fat.h"
#include "input.h"
#include "text.h"
	// 0: under QEMU. 1: on the core as a test scene, somebody below catches the system calls. 2: on the core, alone.
	extern volatile uint32_t hwRun;
	// The end of the heap (syscalls.c).
	extern uint32_t port_heap_end;
	long hwCall(long n, long a, long b, long c, long d, long e);
	void hwLog(const char *text, uint32_t length);
	void trapStart();
	extern void inputArrived(void);
	// The fifth value of a call: llseek's "whence", statx's result.
	long hwWhence = 0, hwResult = 0;
}

using namespace std;

namespace {
	// DATA.PAK (tools/mkgame.py): "ESD1", number of files, then for each file the hash of its name, place and length, sorted by hash.
	struct PakEntry { uint32_t hash, at, size; };
	vector<PakEntry> files;
	struct file pak;
	struct Open { const PakEntry *entry = nullptr; uint32_t at = 0; };
	constexpr int FIRST = 3, OPEN = 8;
	Open handles[OPEN];

	const PakEntry *Find(const char *path)
	{
		uint32_t h = 2166136261u;
		for(const char *s = path; *s; ++s)
			h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
		auto it = lower_bound(files.begin(), files.end(), h, [](const PakEntry &e, uint32_t hash) { return e.hash < hash; });
		return it != files.end() && it->hash == h ? &*it : nullptr;
	}

	Open *Handle(long fd) { return fd >= FIRST && fd < FIRST + OPEN && handles[fd - FIRST].entry ? &handles[fd - FIRST] : nullptr; }

	uint64_t Microseconds()
	{
		static uint32_t high = 0, last = 0;
		const uint32_t t = now();
		if(t < last)
			++high;
		last = t;
		return static_cast<uint64_t>(high) << 32 | t;
	}
}



// Opens DATA.PAK; an error text or null.
const char *PortCardOpen(const char *path)
{
	if(u r = fatFind(path, &pak))
		return fatText(r);
	uint32_t head[2];
	if(u r = fatRead(&pak, 0, head, 8))
		return fatText(r);
	if(head[0] != 0x31445345 || head[1] > 5000)
		return "NOT A DATA FILE OF THIS VERSION";
	files.resize(head[1]);
	if(u r = fatRead(&pak, 8, files.data(), files.size() * sizeof(PakEntry)))
		return fatText(r);
	return nullptr;
}



void hwLog(const char *s, uint32_t n)
{
	volatile uint32_t *const head = reinterpret_cast<volatile uint32_t *>(HW_LOG);
	volatile char *const ring = reinterpret_cast<volatile char *>(HW_LOG + 16);
	constexpr uint32_t SIZE = HW_LOGSIZE - 16;
	uint32_t at = head[0] == HW_LOGMAGIC ? head[1] : 0;
	for(uint32_t i = 0; i < n; ++i)
		ring[(at + i) % SIZE] = s[i];
	head[1] = at + n;
	head[0] = HW_LOGMAGIC;
}



// The numbers and structures are those of rv32 Linux.
long hwCall(long n, long a, long b, long c, long d, long)
{
	switch(n)
	{
	case 56: // openat(folder, path, flags, mode): only reading
	{
		if(c & 3)
			return -EROFS;
		const PakEntry *e = Find(reinterpret_cast<const char *>(b));
		if(!e)
			return -ENOENT;
		for(Open &h : handles)
			if(!h.entry)
			{
				h = {e, 0};
				return &h - handles + FIRST;
			}
		return -EMFILE;
	}
	case 57: // close
		if(Open *h = Handle(a))
			h->entry = nullptr;
		return 0;
	case 62: // llseek(fd, high, low, result, whence)
	{
		Open *h = Handle(a);
		if(!h)
			return -EBADF;
		// "whence" is the fifth one: the place counts from the start, from here or from the end.
		const long base = hwWhence == 0 ? 0 : hwWhence == 1 ? static_cast<long>(h->at) : static_cast<long>(h->entry->size);
		const long to = base + c;
		if(to < 0)
			return -EINVAL;
		h->at = static_cast<uint32_t>(to);
		*reinterpret_cast<int64_t *>(d) = to;
		return 0;
	}
	case 63: // read
	{
		Open *h = Handle(a);
		if(!h)
			return -EBADF;
		if(h->at >= h->entry->size)
			return 0;
		const uint32_t k = min<uint32_t>(static_cast<uint32_t>(c), h->entry->size - h->at);
		PortStore::Settle();
		if(fatRead(&pak, h->entry->at + h->at, reinterpret_cast<void *>(b), k))
			return -EIO;
		h->at += k;
		return static_cast<long>(k);
	}
	case 64: // write: the log
		hwLog(reinterpret_cast<const char *>(b), static_cast<uint32_t>(c));
		return c;
	case 93: case 94: // exit
	{
		extern void hwStop(const char *what, uint32_t a, uint32_t b);
		hwStop("THE GAME HAS ENDED ITSELF, CODE", static_cast<uint32_t>(a), 0);
		return 0;
	}
	case 214: // brk
		return PortStore::GiveWay(static_cast<uint32_t>(a)) ? a : 0;
	case 291: // statx(folder, path, flags, mask, result)
	{
		uint32_t *x = reinterpret_cast<uint32_t *>(hwResult);
		const Open *h = Handle(a);
		const PakEntry *e = h ? h->entry : *reinterpret_cast<const char *>(b) ? Find(reinterpret_cast<const char *>(b)) : nullptr;
		if(!e && !(a >= 0 && a < FIRST))
			return -ENOENT;
		x[1] = 4096;
		x[4] = 1;
		x[7] = e ? 0100444 : 0020666;
		x[10] = e ? e->size : 0;
		return 0;
	}
	case 403: // clock_gettime64
	{
		const uint64_t t = Microseconds();
		uint32_t *p = reinterpret_cast<uint32_t *>(b);
		p[0] = static_cast<uint32_t>(t / 1000000);
		p[1] = 0;
		p[2] = static_cast<uint32_t>(t % 1000000) * 1000;
		p[3] = 0;
		return 0;
	}
	case 407: // clock_nanosleep_time64: (clock, flags, how long)
	{
		const uint32_t *p = reinterpret_cast<const uint32_t *>(c), us = p[0] * 1000000 + p[2] / 1000, t = now();
		while(now() - t < us) {}
		return 0;
	}
	case 34: // mkdirat
		return 0;
	case 172: // getpid
		return 1;
	default:
		return -ENOSYS;
	}
}



// ---- Traps: the keyboard and the mouse interrupt; everything else is a fault in the game.
__asm__(R"(
	.text
	.balign 4
	.globl	hwTrap
hwTrap:
	csrw	mscratch, sp
	la	sp, hwTrapStack + 4096
	addi	sp, sp, -80
	sw	ra, 0(sp)
	sw	t0, 4(sp)
	sw	t1, 8(sp)
	sw	t2, 12(sp)
	sw	t3, 16(sp)
	sw	t4, 20(sp)
	sw	t5, 24(sp)
	sw	t6, 28(sp)
	sw	a0, 32(sp)
	sw	a1, 36(sp)
	sw	a2, 40(sp)
	sw	a3, 44(sp)
	sw	a4, 48(sp)
	sw	a5, 52(sp)
	sw	a6, 56(sp)
	sw	a7, 60(sp)
	csrr	a0, mcause
	bltz	a0, 1f
	csrr	a1, mepc
	mv	a2, ra
	csrr	a3, mscratch
	call	hwFault
1:	call	inputArrived
	lw	ra, 0(sp)
	lw	t0, 4(sp)
	lw	t1, 8(sp)
	lw	t2, 12(sp)
	lw	t3, 16(sp)
	lw	t4, 20(sp)
	lw	t5, 24(sp)
	lw	t6, 28(sp)
	lw	a0, 32(sp)
	lw	a1, 36(sp)
	lw	a2, 40(sp)
	lw	a3, 44(sp)
	lw	a4, 48(sp)
	lw	a5, 52(sp)
	lw	a6, 56(sp)
	lw	a7, 60(sp)
	csrr	sp, mscratch
	mret
)");
extern "C" {
	// Named only in the assembler text above: tell the optimiser that they are needed.
	__attribute__((used, externally_visible)) alignas(16) uint8_t hwTrapStack[4096];
	void hwTrap();
	__attribute__((used, externally_visible)) void hwFault(uint32_t cause, uint32_t pc, uint32_t ra, uint32_t sp);
}
void trapStart() { __asm__ volatile("csrw mtvec, %0" :: "r"(hwTrap)); }



// The end: say why, with the last lines of the log, and wait for a key; then the game is loaded again with the last saved games.
void hwStop(const char *what, uint32_t a, uint32_t b)
{
	extern void PortCoreAgain(const char *why);
	char line[96];
	const uint32_t t = now();
	while(IO(4) & 1 && now() - t < 200000) {}
	say(line, "\n%s %x %x\n", what, a, b);
	hwLog(line, strlen(line));
	textClear(HW_SCREEN0);
	IO(0x0C) = HW_SCREEN0;
	textAt(1, 0, 0x7D08, "THE GAME HAS STOPPED");
	say(line, "%s %x %x", what, a, b);
	textAt(3, 0, 0x7FFF, line);
	textAt(5, 0, 0x3DEF, "THE LAST LINES OF ITS LOG:");
	// Back to the start of the 26th line from the end.
	const volatile uint32_t *head = reinterpret_cast<const volatile uint32_t *>(HW_LOG);
	const volatile char *ring = reinterpret_cast<const volatile char *>(HW_LOG + 16);
	constexpr uint32_t SIZE = HW_LOGSIZE - 16;
	const uint32_t end = head[1], from = end > 8000 ? end - 8000 : 0;
	uint32_t at = end;
	for(int lines = 0; at > from; --at)
		if(ring[(at - 1) % SIZE] == '\n' && ++lines == 27)
			break;
	for(u row = 7; at < end && row < 34; ++row)
	{
		u n = 0;
		for( ; at < end && ring[at % SIZE] != '\n'; ++at)
			if(n < COLS)
				line[n++] = ring[at % SIZE];
		++at;
		line[n] = 0;
		textAt(row, 0, 0x5EF7, line);
	}
	textAt(35, 0, 0x2BEA, "PRESS A KEY TO START IT AGAIN");
	inputResume();
	while(inputKey()) {}
	while(!inputKey()) {}
	say(line, "AFTER A FAULT: %s %x %x", what, a, b);
	PortCoreAgain(line);
}



void hwFault(uint32_t cause, uint32_t pc, uint32_t ra, uint32_t sp)
{
	char line[96];
	say(line, "FAULT %u AT %x, CALLED FROM %x, STACK", cause, pc, ra);
	hwStop(line, sp, cause);
}
#endif
