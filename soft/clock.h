/* The Chameleon's clock chip (NXP PCF2123, with its own battery). Reading only: the core turns whatever a program sends into a reading command (chip/rtl/spi.sv).
 * It lies on the card's lines, so ask it only between two uses of the card, never while something is loading. CC0. */
#pragma once
#include "hw.h"
enum { CLOCK_CORE = 0x26123001 };                 /* the first core that can select the clock chip */
struct clock { u year, month, day, hour, minute, second; };
const char *clockRead(struct clock *c);           /* 0, or why the time cannot be used; takes about half a millisecond */
u clockFat(const struct clock *c);                /* as the folders of a FAT card have it: date << 16 | time, in steps of two seconds */
