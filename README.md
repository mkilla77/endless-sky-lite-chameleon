# Endless Sky Lite for the Turbo Chameleon 64

A dedicated FPGA core for the **Turbo Chameleon 64 V2** that plays one game: a reduced version of
[Endless Sky](https://endless-sky.github.io) 0.11.4, the open-source space trading and combat game.
The whole computer (a 100 MHz RISC-V processor, its graphics chip, sound, SD card and input) sits in the Chameleon's FPGA;
the game itself is the real Endless Sky code, not a remake.

| | |
|---|---|
| ![Title menu](docs/img/title.png) | ![A battle](docs/img/battle.png) |
| ![Trading](docs/img/trade.png) | ![Shipyard](docs/img/shipyard.png) |

*An unofficial, changed version. It is not made or supported by the Endless Sky team: please don't report its faults to them.*

## What you get

- Human space with its ships, outfits, missions, trade, jobs, shipyards, star map and fights
- 800x600, 32,768 colours, about 30 pictures per second in flight; the game's clock always runs at full speed
- Sound effects with 16 voices, mouse, PC or C64 keyboard, joystick or pad with your own button layout
- Pilots and settings saved on the SD card

**Left out:** alien regions, music, plugins, motion blur. Pictures have half the size and 256 colours each. Pilots from the PC version
cannot be loaded. Big fights and systems full of asteroids get slower (in tests about 21 pictures per second on average in a large
battle, 5 at the worst moment); two settings help: "Most ships in a system" and "Asteroid fields".

## What you need

- A Turbo Chameleon 64 **V2** (Cyclone 10 LP). The core does **not** run on the first Chameleon (V1).
- A monitor on the VGA port that takes 800x600 at 60 Hz
- An SD card, FAT32, with 250 MB free. A spare one is best.
- A mouse and a keyboard. Joysticks and pads go into the docking station.

Tested on **one** Chameleon V2 in a docking station. It has never been tried in a Chameleon that is plugged into a C64, so please don't use it that way.

## Set-up

Download `endless_sky_lite_1.0.zip` (107 MB) from [Releases](../../releases).

**1. The core, once.** This writes to the Chameleon's flash chip, at your own risk.
- Take the SD card **out** of the Chameleon and connect it to the PC by USB.
- Choose an **empty core slot**, for example 9. **Never slot 0: it holds the C64 core.**
- Write `1_core\eslite_a4.rbf` into it with iComp's Chaco tools: `chacocmd --flashrbf 9 eslite_a4.rbf`

  `chacocmd` does not check the slot number: a letter, an empty text or `09` counts as **slot 0**. Type the plain number and look twice.

**2. The card.** Copy everything **inside** `2_card` to the root of the card: `ESLITE.BIN` and the folder `ESLITE`.

**3. The file for your pilots, only once.** Copy `3_first_time_only\SAVES.DAT` into the card's folder `ESLITE`.
Never copy it again later: it would replace your pilots.

**4. Start.** Put the card in while the power is off. In the Chameleon's menu: Launch Core, then the letter of the slot (9 = J).
The title menu appears after about 10 seconds. "Quit" there starts the core in slot 0 again; switching the power off and on does the same.

**Nothing happens after Launch Core?** With a USB cable to a PC the start can wait until the PC asks something. Run
`board\awake.pyw` from this repository on the PC (Windows, Python 3), or try it with the cable pulled out.

## The updater

For later releases of Endless Sky there is a Windows program with a window: it downloads the newest release, converts it for the Chameleon,
plays 12 test scripts in an emulator and copies the changed files to the card, after asking you. It never touches your pilots.
Download `endless_sky_lite_updater_1.0.zip` from [Releases](../../releases); it needs Python 3 and Docker Desktop. **You don't need it to play.**

It cannot bring everything: when Endless Sky's own program changes too much, it says so and copies nothing. Then a new game program is needed from here.
So far it has copied into folders on a PC, not yet onto a real card.

## Playing

The keys, the joystick functions and how to back up your pilots are in [`ESLITE\README.TXT`](eslite/game/card-readme.txt) on the card.
The most important ones: arrows fly, Tab fires, L lands, M map, J jump, Esc menu.

The game saves by itself when you land, take off or press Esc on a planet. A flight is not saved.

## Known problems

- **An SD card can crash while the game saves.** It happened once in the tests; whether the card or its power supply was the cause is not
  known. The game then says "THE CARD HAS CRASHED": leave the Chameleon on, take the card out, wait five seconds and put it in again.
  In the emulator the game saves by itself after that; it has not been needed on real hardware yet. Keep a backup of `SAVES.DAT`.
- Tested in the emulator only, not confirmed on real hardware yet: "Quit" in the title menu, and a start without a USB cable to a PC.
- Mega Drive pads have only two usable buttons (B and C) on the docking station.

## Building it yourself

[docs/BUILD.md](docs/BUILD.md): the game program, the card, the core. `eslite/release/build.sh` rebuilds exactly the program of the release.

| Folder | |
|---|---|
| `chip/`, `gfx/`, `cpu/` | the core: top level and peripherals, the graphics chip, the processor (VexRiscv with changes) |
| `syn/` | compiling the core with Quartus 18.1 |
| `soft/` | drivers without an operating system: SD card, FAT32, saving, sound, input |
| `eslite/` | the game: Endless Sky's source with our changes (`src/`), what replaces SDL and OpenGL (`port/`), tools and tests |
| `board/` | PC tools for the real board (Python), a fast emulator of the core, the program that starts the game from the card |
| `updater/` | makes the card's files from an installed Endless Sky, with a window |
| `sim/` | speed measurements of the processor |

Some comments mention result files (`stage3-results.md` and others): these are private working notes and not part of the repository.

## Licences and credits

- **Endless Sky** by Michael Zahniser and many others: program GPL-3.0-or-later, pictures and sounds mostly CC BY-SA 4.0 or public domain,
  each listed in Endless Sky's [`copyright`](https://github.com/endless-sky/endless-sky/blob/v0.11.4/copyright) file and in
  `COPYRIGHT.TXT` and `CREDITS.TXT` on the card. Pictures and sounds were converted (smaller, fewer colours); they keep their licences.
- **This project** (core, port, tools): GPL-3.0-or-later, see [LICENSE](LICENSE); a few files say CC0.
- **VexRiscv** processor by the SpinalHDL contributors (MIT), **Chameleon board files** by Peter Wendrich (LGPL-3.0-or-later),
  **newlib** and GCC's runtime libraries. All texts: [LICENSES](LICENSES), overview: [THIRD-PARTY.md](THIRD-PARTY.md).

By mKilla, made with Claude (Anthropic's AI).
