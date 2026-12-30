// ES-lite: --check runs the original code next to each exact shortcut and stops the program at
// the first difference. Off in normal runs.
#pragma once
#include <cstdint>

namespace PortCheck {
	extern bool enabled;
	// Comparisons made, by kind: collision queries, ammunition without recalculation, masks.
	extern uint64_t lines, rings, ammo, masks;
	[[noreturn]] void Fail(const char *what);
	void Print();
}
