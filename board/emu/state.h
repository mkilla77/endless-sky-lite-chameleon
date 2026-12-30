// A saved moment of the emulator (emu --save MS:FILE): this, then the 32 MB of memory. chip/sim/tb.cpp continues it on the exact chip (state=FILE). CC0.
#pragma once
#include <cstdint>
struct State { char magic[8]; uint32_t x[32], f[32], pc, mstatus, mie, mtvec, mscratch, fcsr, draw, show, ien, ctl, spi, crcOn, list, pictures; double ns; };
