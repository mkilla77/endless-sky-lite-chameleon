/* The ES-lite chip as seen from C (register map: chip/rtl/io.sv, spi.sv, audio.sv). CC0. */
#pragma once
typedef unsigned u; typedef unsigned short u16; typedef unsigned char u8; typedef volatile unsigned vu; typedef unsigned long long u64;
#ifndef IO /* the tests on the PC have none */
#define IO(o) (*(vu *)(0xF0000000u + (o)))
#endif
static inline void fence(void) { __asm__ volatile(".word 0x0000500F"); }  /* throws the data cache away; memory always holds everything (write-through) */
static inline u now(void) { return IO(0x14); }                            /* microseconds */
