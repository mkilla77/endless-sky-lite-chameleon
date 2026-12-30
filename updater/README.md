# ES-lite Updater

Brings the content of a newer Endless Sky onto the SD card of the Chameleon game: it downloads (or reads an installed copy),
converts, tests in the emulator and copies only the files that changed. It never touches the Chameleon itself.

## How to use it

1. Start **Docker Desktop** and wait until it says "running".
2. Put the SD card into the PC's card reader.
3. Double-click **`updater.pyw`** in this folder.
4. **Where is the game?** Choose the card (its root, for example `F:\`). Any other folder works too, to try it out.
5. **Which Endless Sky?** "Download the newest version" (about 370 MB, checked with GitHub's checksum) or "Use an installed copy"
   (it is only read, never changed).
6. Press **Update**. After the tests a question shows the drive's name, its size and the files. Only **Yes** copies.
7. Eject the card in Windows, put it back into the Chameleon.

It takes about 1½ minutes, or about 8 with the hour-long tour (the tick box). Keep the tick for a new version: the tour is the best
test of the memory. The same version a second time takes seconds, because the finished files are kept.
**Stop** works at any time; the card then stays as it was.

## What is updated by itself, and what is not

| Changes in Endless Sky | What the updater does |
|---|---|
| Ships, outfits, missions, planets, prices, pictures, sounds | converts them |
| New alien folders in `data` | leaves them out and names them: only human space fits into the memory |
| New keywords our program does not know | lists **all** of them with the places; "no longer works" means the word worked before |
| Screens, game rules, key settings (`data/_ui`, `data/gamerules.txt`, `keys.txt`) | keeps those of the version our program was made from, because they belong to the program |
| Endless Sky's own C++ program | **not included**; it only says how many files changed |

If a test fails, or the game no longer fits into the memory, **nothing is copied** and the window says why.

### When it says the game program must be brought to a new version

That is work for a developer, not for this updater: merge `eslite/patches/es-v0.11.4-eslite.diff` into the new source
(`upstream/endless-sky`), build `eslite/build/final/game.elf` again and repeat the speed tests. Afterwards the updater
follows by itself: it reads the program's version from `upstream/endless-sky/credits.txt` and rebuilds its tools (`native/check.cpp` may need small changes).

**Expect this with the next release.** The dry run on 2026-12-29 with the unfinished 0.11.5 showed that it writes many properties in a
new way (`"hyperdrive"` instead of `"hyperdrive" 1`). Our 0.11.4 program skips those, so ships cannot jump. The updater noticed it,
listed the 14 keywords and refused to copy.

## If something goes wrong

| Message | What to do |
|---|---|
| Docker Desktop is not running | start it, wait, press Update again |
| Tests failed | nothing was copied; open an issue with `REPORT.TXT` and `log.txt` from the folder named in the message |
| GitHub answers only a limited number of questions | wait an hour, or use an installed copy |
| The card gives back other data | the old files are still there; try another card or reader |

A test can also fail by chance: battles differ with every change of the data. Look at the log before you blame the release.

## For developers

- Without a window: `python -m eslup FOLDER [--installed FOLDER | --development] [--short] [--yes]`. `--development` takes today's
  unfinished build from GitHub and shows what is coming; use a test folder.
- Quick tests (2 seconds, no Docker): `python -m unittest discover -s tests`
- `eslup/job.py` whole flow · `github.py` release and download · `convert.py` + `box/convert.sh` conversion in its own container
  (`eslite-updater-…`, image `gamecore-stage1`) · `box/test.sh` one test script · `words.py` unknown keywords · `content.py` what is new ·
  `card.py` compare, copy, read back · `native/check.cpp` reader made from our program's sources, with every warning.
- The project outside this folder is only read. `work/` (downloads, finished files, logs) can be deleted at any time.
- `GAME.GAM` differs a little after every conversion (clock and process numbers of the loading run); `ART.PAK` and `DATA.PAK` of
  v0.11.4 are identical to `board/playcard` and `board/playcard-moving` (build i4, moving pictures).
- `ESLITE/VERSION.TXT` on the card is written by the updater; without it the version is read from `CREDITS.TXT`.
