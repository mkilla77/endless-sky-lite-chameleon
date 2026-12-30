// ES-lite port: uname() for Logger's system line.
#pragma once
#include <string.h>
struct utsname { char sysname[65], nodename[65], release[65], version[65], machine[65]; };
static inline int uname(struct utsname *u)
{
	memset(u, 0, sizeof(*u));
	strcpy(u->sysname, "ES-lite");
	strcpy(u->release, "bare-metal");
	strcpy(u->version, "rv32");
	strcpy(u->machine, "riscv32");
	return 0;
}
