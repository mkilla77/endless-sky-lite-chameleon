/* ES-lite, Stage 3d: who lives where in the core's 32 MB. Used by the game (ES_HW) and by its loader (board/play). CC0.
 *   00001000  loader (stays there; the game jumps to it to be loaded again)          0000FE00  its letter box, below it its stack
 *   00010000  the game: code, data, heap; above the heap, up to 1D80000: pictures from the card (PortStore)
 *   01D80000  last lines of the log    01D90000, 01E7A600  two screens    01F64C00  palettes    01F74C00  sounds    01FB0000 - 02000000  stack */
#pragma once
#define HW_LOADER 0x1000u
#define HW_BOX 0xFE00u        /* words: "KEEP", address, bytes: what lives on when the game is loaded again; or 0 */
#define HW_KEEP 0x5045454Bu
#define HW_CARD 0x44524143u   /* the loader was started from the card */
#define HW_LOG 0x1D80000u     /* words: "LOG1", bytes written so far; then a ring of characters */
#define HW_LOGMAGIC 0x31474F4Cu
/* A picture for the PC (es.py shot): it writes a number to HW_LOG + 8; the game draws the next picture a second time, to a place of its own,
 * writes that address to HW_LOG + 12 and 0 to HW_LOG + 8. 2 there gives the place back. HW_LOG + 12 holds 1 while there is no picture. */
#define HW_ASK (HW_LOG + 8u)
#define HW_PICTURE (HW_LOG + 12u)
#define HW_GIVEBACK 2u
#define HW_LOGSIZE 0x10000u
#define HW_SCREEN0 0x1D90000u
#define HW_SCREEN1 0x1E7A600u
#define HW_POOL 0x1F64C00u    /* 64 palettes of 1 KB, changed by a swizzle */
#define HW_SOUNDS 0x1F74C00u
#define HW_STACK 0x1FB0000u
#define HW_GAME 0x32475345u   /* "ESG2", the first word of ESLITE/GAME.GAM */
