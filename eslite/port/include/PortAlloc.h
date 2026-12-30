// SPDX-License-Identifier: CC0-1.0
// ES-lite: a small-object pool behind operator new and delete (see PortAlloc.cpp).

#pragma once

#include <cstddef>

namespace PortAlloc {
	// Off with --no-pool.
	extern bool enabled;
	// Blocks handed out from the pool and from malloc (through operator new).
	extern size_t poolBlocks;
	extern size_t mallocBlocks;

	// Reserve the arena; later small allocations come from it. Call after loading.
	void Enable();
	// Pages of the arena in use (1 KB each).
	size_t PagesUsed();
	// Bytes in use; dump: a list of who has asked for them since Enable() (only with -DPORT_LEAKS).
	size_t InUse(bool dump = false);
	// Bytes the heap has taken from the machine (in use and free pieces).
	size_t Taken();
}
