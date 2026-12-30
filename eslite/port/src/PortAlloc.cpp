// SPDX-License-Identifier: CC0-1.0
// ES-lite: a small-object pool behind operator new and delete.
//
// newlib's malloc and free cost about 50 instructions each, plus cache misses, and
// ES allocates about 440 small objects per frame in a fight (temporary vectors,
// strings, map nodes). After loading, PortAlloc::Enable() reserves one fixed arena;
// blocks of up to 256 bytes then come from per-size free lists in it (32 classes,
// 8 bytes apart), carved from 1 KB pages that each hold one size class. Larger
// blocks, blocks freed from before Enable(), and requests that find the arena full
// go to malloc and free as before.

#include "PortAlloc.h"
#include "PortRender.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

extern "C" void port_say(const char *what, unsigned long a, unsigned long b);

namespace PortAlloc {
	bool enabled = true;
	size_t poolBlocks = 0;
	size_t mallocBlocks = 0;
}

namespace {
	// 256 KB were full after the title menu: one request in five went to malloc in a fight.
	constexpr size_t ARENA = 512 * 1024;
	constexpr size_t PAGE_SHIFT = 10;
	constexpr size_t PAGE = size_t(1) << PAGE_SHIFT;
	constexpr size_t PAGES = ARENA / PAGE;
	constexpr size_t MAX_SMALL = 256;
	constexpr size_t CLASSES = MAX_SMALL / 8 + 1;

	struct FreeBlock { FreeBlock *next; };

	char *arena = nullptr;
	char *arenaEnd = nullptr;
	size_t nextPage = 0;
	uint8_t pageClass[PAGES];
	FreeBlock *freeList[CLASSES];

	// Carve a new page into blocks of the given class. Returns false if the arena is full.
	bool Refill(size_t c)
	{
		if(nextPage == PAGES)
			return false;
		size_t page = nextPage++;
		pageClass[page] = static_cast<uint8_t>(c);
		size_t size = c * 8;
		char *first = arena + page * PAGE;
		size_t count = PAGE / size;
		// Link the blocks in address order.
		FreeBlock *head = nullptr;
		for(size_t i = count; i-- > 0; )
		{
			FreeBlock *b = reinterpret_cast<FreeBlock *>(first + i * size);
			b->next = head;
			head = b;
		}
		freeList[c] = head;
		return true;
	}

#ifdef PORT_LEAKS
}
extern "C" void **__libc_stack_end;
extern "C" char __executable_start;
namespace {
	// For the PC build with -DPORT_LEAKS -fno-omit-frame-pointer: who has asked for the memory that is in use?
	struct Tracked { Tracked *before, *next; size_t size; void *callers[8]; bool late; };
	Tracked all = {&all, &all, 0, {}, false};
	size_t inUse = 0;
	bool late = false;

	__attribute__((noinline)) void *Allocate(size_t size)
	{
		Tracked *t = static_cast<Tracked *>(std::malloc(sizeof(Tracked) + size));
		t->size = size;
		t->late = late;
		void **frame = static_cast<void **>(__builtin_frame_address(0));
		for(void *&caller : t->callers)
		{
			caller = frame ? frame[1] : nullptr;
			void **up = frame ? static_cast<void **>(*frame) : nullptr;
			frame = up > frame && up < __libc_stack_end - 2 ? up : nullptr;
		}
		t->next = &all;
		t->before = all.before;
		all.before->next = t;
		all.before = t;
		inUse += size;
		return reinterpret_cast<char *>(t) + sizeof(Tracked);
	}

	void Release(void *p)
	{
		if(!p)
			return;
		Tracked *t = reinterpret_cast<Tracked *>(static_cast<char *>(p) - sizeof(Tracked));
		t->next->before = t->before;
		t->before->next = t->next;
		inUse -= t->size;
		std::free(t);
	}
#else
	// Nothing left: the texts that were kept to save time go first.
	__attribute__((noinline, cold)) void *Last(size_t size)
	{
		PortRender::DropTexts();
		void *p = std::malloc(size);
#ifdef __riscv
		port_say(p ? "MEMORY IS SHORT, BYTES WANTED AND IN USE" : "NO MEMORY, BYTES WANTED AND IN USE", size, mallinfo().uordblks);
#endif
		if(!p)
			std::abort();
		return p;
	}

	inline void *Allocate(size_t size)
	{
		if(arena && size <= MAX_SMALL)
		{
			size_t c = size ? (size + 7) >> 3 : 1;
			FreeBlock *b = freeList[c];
			if(b || (Refill(c) && (b = freeList[c])))
			{
				freeList[c] = b->next;
				++PortAlloc::poolBlocks;
				return b;
			}
		}
		void *p = std::malloc(size ? size : 1);
		if(!p)
			p = Last(size ? size : 1);
		if(arena)
			++PortAlloc::mallocBlocks;
		return p;
	}

	inline void Release(void *p)
	{
		char *c = static_cast<char *>(p);
		if(c >= arena && c < arenaEnd)
		{
			size_t cls = pageClass[static_cast<size_t>(c - arena) >> PAGE_SHIFT];
			FreeBlock *b = static_cast<FreeBlock *>(p);
			b->next = freeList[cls];
			freeList[cls] = b;
		}
		else
			std::free(p);
	}
#endif
}



// The size of everything in use, and (dump) who has asked for what since the title menu: one line per place, addresses for addr2line.
size_t PortAlloc::InUse(bool dump)
{
#ifdef PORT_LEAKS
	if(dump)
	{
		struct Place { void *const *callers; size_t bytes, blocks; };
		static Place places[20000];
		size_t count = 0;
		for(Tracked *t = all.next; t != &all; t = t->next)
			if(t->late)
			{
				size_t h = 0;
				for(void *c : t->callers)
					h = h * 31 + reinterpret_cast<size_t>(c);
				for(h %= 20000; places[h].callers && std::memcmp(places[h].callers, t->callers, sizeof(t->callers)); h = (h + 1) % 20000) {}
				if(!places[h].callers && ++count > 19000)
					break;
				places[h].callers = t->callers;
				places[h].bytes += t->size;
				++places[h].blocks;
			}
		std::sort(places, places + 20000, [](const Place &a, const Place &b) { return a.bytes > b.bytes; });
		for(size_t i = 0; i < 60 && places[i].bytes; ++i)
		{
			std::fprintf(stderr, "LEAK %zu %zu", places[i].bytes, places[i].blocks);
			for(int k = 0; k < 8; ++k)
				std::fprintf(stderr, " %#zx", static_cast<char *>(places[i].callers[k]) - &__executable_start);
			std::fputc('\n', stderr);
		}
	}
	return inUse;
#else
	return dump ? 0 : mallinfo().uordblks;
#endif
}



size_t PortAlloc::Taken()
{
	return mallinfo().arena;
}



void PortAlloc::Enable()
{
#ifdef PORT_LEAKS
	late = true;
	return;
#endif
	if(!enabled || arena)
		return;
	char *a = static_cast<char *>(std::malloc(ARENA + PAGE));
	if(!a)
		return;
	// Align the arena to a page, so page numbers come from the address alone.
	uintptr_t aligned = (reinterpret_cast<uintptr_t>(a) + PAGE - 1) & ~uintptr_t(PAGE - 1);
	arenaEnd = reinterpret_cast<char *>(aligned) + ARENA;
	arena = reinterpret_cast<char *>(aligned);
}



size_t PortAlloc::PagesUsed()
{
	return nextPage;
}



void *operator new(size_t size)
{
	return Allocate(size);
}



void *operator new[](size_t size)
{
	return Allocate(size);
}



void *operator new(size_t size, const std::nothrow_t &) noexcept
{
	return Allocate(size);
}



void *operator new[](size_t size, const std::nothrow_t &) noexcept
{
	return Allocate(size);
}



void operator delete(void *p) noexcept
{
	if(p)
		Release(p);
}



void operator delete[](void *p) noexcept
{
	if(p)
		Release(p);
}



void operator delete(void *p, size_t) noexcept
{
	if(p)
		Release(p);
}



void operator delete[](void *p, size_t) noexcept
{
	if(p)
		Release(p);
}
