/* SD card. Reading only: the write command exists only in programs that are built with SD_WRITE (the game, for soft/save.c). CC0. */
#pragma once
#include "hw.h"
enum { SD_OK, SD_NONE, SD_VOLTAGE, SD_NOTREADY, SD_REFUSED, SD_TIMEOUT, SD_BADTOKEN, SD_CRC, SD_ADDRESS, SD_WRITEERROR, SD_OTHER, SD_CRASHED };
extern const char *const sdText[];
struct slip { u error, stage, block, count, said, status, us; }; /* a write that went wrong. stage: 0 busy before it, 1 the command, 2 a block, 3 the end; said: the card's answer there; status: its answer to CMD13 */
struct card { u ready, high, sectors, retries, lastError, worst; u8 cid[16], csd[16]; u again, slips; struct slip slip[4]; }; /* high: addresses in blocks (SDHC, SDXC); worst: longest wait for a block, microseconds; again: how often the card had to be started again; slips: failed tries of sdWrite since somebody has set this to 0; the first four are kept */
extern struct card sd;
u sdInit(void);                                   /* finds and starts the card */
u sdRead(u sector, void *to, u count);            /* waits for the end; "to" must be a multiple of 4. After errors it tries again, from the third time on more slowly (and stays slow). A card that has lost its state is started again, if it is the same one */
/* In the background: sdStart, then sdBusy until it says 0, then sdEnd. Up to 127 blocks at once go without the CPU; for more, sdBusy must be called now and then. */
u sdStart(u sector, void *to, u count); u sdBusy(void); u sdEnd(void);
extern u sdDivider;                               /* 1 = 25 MHz, 2 = 16.7, 3 = 12.5; bit 9: read the card's answers 10 ns earlier (margin test) */
#ifdef SD_WRITE
/* Writing. Only into areas that were named with sdAllow before; everything else is refused before the card gets a command. */
u sdAllow(u first, u count);                      /* up to 65 areas */
void sdForbid(void);                              /* none any more */
void sdTake(void);                                /* the area named last not any more */
u sdWrite(u sector, const void *from, u count);   /* waits until the card has stored it; tries four times, the last time block by block. All sectors must lie in one area.
	If the card does not even take the first command, it may have been out of its place: then all areas are forgotten, and the caller has to look again where its file lies */
#endif
