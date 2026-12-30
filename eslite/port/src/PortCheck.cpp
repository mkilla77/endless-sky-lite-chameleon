// ES-lite: see PortCheck.h.
#include "PortCheck.h"

#include <cstdio>
#include <cstdlib>

namespace PortCheck {
	bool enabled = false;
	uint64_t lines = 0, rings = 0, ammo = 0, masks = 0;

	void Fail(const char *what)
	{
		printf("CHECK FAILED: %s\n", what);
		fflush(stdout);
		_Exit(3);
	}

	void Print()
	{
		if(enabled)
			printf("CHECK passed: %llu line queries, %llu ring queries, %llu shots without recalculation,"
				" %llu mask tests\n",
				static_cast<unsigned long long>(lines), static_cast<unsigned long long>(rings),
				static_cast<unsigned long long>(ammo), static_cast<unsigned long long>(masks));
	}
}
