/* Saved games on the card: one prepared file, ESLITE/SAVES.DAT (made once by eslite/tools/mksaves.py and copied by the user). The program writes only
 * into the sectors of this file: it never changes the file table, a folder or any other file. CC0.
 * The file: sector 0 a head that is never written here; from sector 8 on two places of 4092 sectors. A place: one sector that says number, length and
 * checksum of the data, then the data. A new save goes into the older place, data first, that sector last, and is read back. So whatever happens while
 * writing, the save before it is still there. */
#pragma once
#include "fat.h"
enum { SAVE_SECTORS = 8192, SAVE_FIRST = 8, SAVE_ROOM = 4092, SAVE_MOST = (SAVE_ROOM - 1) * 512 };
struct saves { u ready, number, place, bytes, check, time; }; /* number 0: nothing saved yet; time: microseconds of the last saveWrite */
extern struct saves saves;
const char *saveOpen(void);                       /* finds the file and the newest good save in it. 0, or why it cannot be used. The card must be mounted */
const char *saveRead(void *to);                   /* the newest save, saves.bytes long; "to" must be a multiple of 4 */
const char *saveWrite(const void *from, u bytes); /* 0, or what went wrong: then the save before it is still good. Does nothing if this is what the card has already. If the card had to be started again, the file is looked for anew before anything is written */
