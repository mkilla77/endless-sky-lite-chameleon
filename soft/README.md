# Low-level software for the core (since step 3c)

C code without a library, shared by the test kit (`../board/kit`) and later by the game. Tested on the simulated board; `fat.c` also on the PC with damaged data. On the real board since 2026-12-23 (one SDHC card, PS/2 keyboard and mouse, the user's other devices).

| File | What it does |
|---|---|
| `hw.h` | registers, clock, throwing the data cache away |
| `sd.c` | SD and SDHC cards: reading; writing only in programs built with `-DSD_WRITE`, see below. Blocks come through the chip's copy unit, in the background if wanted (`sdStart`, `sdBusy`, `sdEnd`). A failed read is repeated, from the third try on more slowly. A card that has lost its state is started again, but only once it has finished writing; afterwards nothing may be written until `save.c` has found the file again. Another card is refused |
| `fat.c` | FAT32, reading only: long names, folders, files in pieces. FAT16 and exFAT are recognised and get a message |
| `save.c` | the saved games in one prepared file on the card (its layout is described in `save.h`). Only in the game |
| `clock.c` | date and time from the Chameleon's clock chip, reading only, for cores from 26123001 on. Two equal answers in a row are needed; a clock that has stood still, is not set or answers nonsense gives a reason instead of a time. `test/clocktest.cpp` compares every hour until 2099 with the C library |
| `snd.c` | sounds from memory or from 16-bit mono WAV files; 16 channels |
| `input.c` | PS/2 keyboard, mouse with and without wheel, C64 keyboard, four joysticks, buttons. Keyboard and mouse have a store each, so a program that is busy for some seconds loses no key (`test/inputtest.sh`). Joysticks: `inputSticks()` gives all four; the timer's interrupt looks at them 500 times a second, bridges gaps of up to 22 ms of worn contacts and keeps a touch until the program has asked (`test/sticktest.c`, part of `inputtest.sh`) |
| `text.c` | 66 x 37 characters with an own 5x7 font, mouse pointer |
| `test/` | `mkfat.py` makes FAT32 images (scattered files, with and without partition table), `fattest.c` compares every file and feeds damaged data. `savetest.sh` cuts the power at every block of many saves, tears and garbles blocks, and looks at every sector of the card afterwards, also with the cut in the folder's sector. With the whole game: `../eslite/tools/cardfail.sh`, 14 ways a card can fail |

**Writing to the card** (since 2026-12-29): only the game contains write commands, and only into the file `ESLITE/SAVES.DAT`, which the PC makes (`../eslite/tools/mksaves.py`) and the user copies to the card.
- The start program (`ESLITE.BIN`), the test kit and all others are built without `SD_WRITE`; no write command is in them.
- `sdWrite()` refuses every block that was not allowed with `sdAllow(first, count)`. `save.c` allows only the pieces of that file, found through the FAT, after its size and its first block have been checked. The FAT and other files are never written; the file never grows.
- **The date (since version 1.1, 2026-12-30):** after a save has been written and read back, and only if the card took everything at the first try, `save.c` sets the date in the file's own entry in the folder `ESLITE`: six bytes, with the entry checked before (name, size, place) and read back after. This is the only write outside the file. It needs a core with the clock; on older ones the folder is never written. **The price:** if the power fails in the very millisecond of this write, the folder's sector can be damaged. The pilots are then still on the card: `python ../eslite/tools/cardsaves.py find IMAGE FILE` gets them out of an image of it (tested).
- Each save goes to the older of two places: data, read back, then its head, read back. So a power cut leaves the new or the previous save, whole.
- If no good save is found and a place could not be read, nothing is written at all: a loose card must not cost the pilots.

**Sounds:** use 24 or 48 kHz. The mixer does not interpolate: at these two rates every sample is played equally long. A 1 kHz tone is then 50 dB above everything else below 20 kHz, but only 28 dB with 44.1 kHz samples (measured in simulation).
