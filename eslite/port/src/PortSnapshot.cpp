// ES-lite port: snapshots (see PortSnapshot.h), and two small things that every main program needs.
#include "PortSnapshot.h"

#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <unordered_set>

class Sprite;

using namespace std;

extern "C" {
	extern size_t port_heap_peak;
}
#if !defined(__riscv)
size_t port_heap_peak = 0;
#endif

// The sprites that were drawn while recording is on (for the statistics of the benchmark).
namespace PortSpriteUse {
	bool recording = false;
	unordered_set<const Sprite *> used;
	void Note(const Sprite *sprite)
	{
		if(recording)
			used.insert(sprite);
	}
}

namespace {
#if defined(__riscv)
	jmp_buf snapshotContext;
	char snapshotMaps[8192];

	__attribute__((noinline)) bool SaveSnapshot(const char *path)
	{
		fflush(stdout);
		if(setjmp(snapshotContext))
			return true;
		uintptr_t sp, gp;
		__asm__ volatile("mv %0, sp; mv %1, gp" : "=r"(sp), "=r"(gp));
		// The end of the stack, from the line of /proc/self/maps that holds sp.
		uintptr_t stackEnd = 0;
		int in = open("/proc/self/maps", O_RDONLY);
		size_t length = 0;
		for(ssize_t n; length < sizeof(snapshotMaps) - 1 && (n = read(in, snapshotMaps + length, sizeof(snapshotMaps) - 1 - length)) > 0; )
			length += n;
		close(in);
		for(char *line = snapshotMaps; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : nullptr)
		{
			char *next;
			uintptr_t from = strtoul(line, &next, 16);
			uintptr_t to = strtoul(next + 1, nullptr, 16);
			if(sp >= from && sp < to)
				stackEnd = to;
		}
		uint32_t heapEnd = reinterpret_cast<uintptr_t>(sbrk(0));
		uint32_t header[] = {0x50414E53, static_cast<uint32_t>(gp), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&snapshotContext)),
			static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&longjmp)), heapEnd, 2};
		uint32_t regions[2][2] = {{0x10000, heapEnd - 0x10000}, {static_cast<uint32_t>(sp), static_cast<uint32_t>(stackEnd - sp)}};
		int out = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		write(out, header, sizeof(header));
		for(auto &region : regions)
		{
			write(out, region, sizeof(region));
			for(uint32_t done = 0; done < region[1]; )
			{
				ssize_t n = write(out, reinterpret_cast<const char *>(region[0] + done), region[1] - done);
				if(n <= 0)
					break;
				done += n;
			}
		}
		close(out);
		return false;
	}
#endif
}



bool PortSnapshot::Save(const char *path)
{
#if defined(__riscv)
	return SaveSnapshot(path);
#else
	fprintf(stderr, "no snapshot %s: this is the PC build\n", path);
	return false;
#endif
}
