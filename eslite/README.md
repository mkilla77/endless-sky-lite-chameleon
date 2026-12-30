# ES-lite Stages 1 and 1b: Endless Sky on a bare-metal RV32 target, measured in QEMU

This folder builds Endless Sky v0.11.4's game code for a bare-metal RISC-V target (newlib, one thread, no OS, no SDL/OpenGL/OpenAL) and runs it under `qemu-riscv32` with a small plugin that counts instructions, memory accesses and cache misses per game step. Results: `../stage1-results.md` (Stage 1) and `../stage1b-results.md` (Stage 1b: data diet, `float` port, hot spots, profile-guided build, reference renderer).

Nothing here touches the Chameleon. Everything runs in the Docker image `gamecore-stage1` (`../docker/Dockerfile`: Debian bookworm-slim, xPack riscv-none-elf-gcc 15.2.0-1, QEMU 10.1.2 built with plugins).

## Layout

| Path | What |
|---|---|
| `src/` | working copy of ES v0.11.4 `source/` (from `../upstream/endless-sky`, a partial clone without images and sounds), with small `#ifdef ES_ESLITE` patches: `Engine.h/.cpp` (benchmark hooks), `image/Mask.cpp` (ellipse masks when there are no pixels), `image/Sprite.cpp` (records drawn sprites), `UniverseObjects.cpp` (heap per data node type). `src/windows/` removed. `patches/es-v0.11.4-eslite.diff` lists every change |
| `port/include/` | stand-in headers: SDL2 subset, OpenGL/GLEW as counting no-ops, OpenAL types, libuuid, minizip type, `sys/utsname.h`, `port_threads.h` (single-thread `std::mutex`, `condition_variable`, `promise`, `future`, `shared_future`, forced in with `-include` for the newlib build) |
| `port/src/` | replacements for ES files: `Files.cpp` (virtual file index; reads real data files, keeps writes in memory), `TaskQueue.cpp` (synchronous), `ImageBuffer.cpp` (image sizes from a manifest, pixels only for fonts), `Audio.cpp` (no sound; also replaces `Music.cpp`, `Sound.cpp`), `GameWindow.cpp` (fixed 1024x768), `ZipFile.cpp` (no zips), `syscalls.c` (newlib system calls for qemu-riscv32 Linux user mode, atomics, peak-heap `sbrk`) |
| `bench/bench.cpp` | the benchmark: loads all data, new pilot, buys a Sparrow, takes off, runs N steps at 60 Hz, draws every 2nd step; `--scenario fight --ships N` adds a Republic fleet and a pirate fleet facing each other in front of the player |
| `tools/insnmark/insnmark.c` | QEMU plugin: instruction, load and store counts, I-cache and write-through D-cache model, per-block profile; reports at marker instructions `slti x0, x0, ID` |
| `tools/run.sh`, `tools/sweep.sh`, `tools/sweep2.sh` | run one case / the Stage 1 sets inside the container. A flat profile: add `profile=/work/eslite/results/<case>.prof` to the plugin options, then `python -I tools/profile.py <symbols from riscv-none-elf-nm -n -C --defined-only> results/<case>.prof` |
| `tools/analyze.py`, `tools/profile.py` | per-step statistics and cycle estimates; flat function profile |
| `tools/image_manifest.py` | image sizes from the PNG/JPEG headers by HTTP range requests (no image downloads) → `assets/image_manifest.tsv` |
| `tools/png_to_raw.py`, `tools/make_index.sh` | raw pixels for the 2 font images (`assets/raw/`); the file index (`build/eslite-index.txt`) |
| `results/` | raw outputs: `<case>.txt` (program), `<case>.marks` (plugin), `<case>.prof` (profiles); `render_*/` reference-renderer frames and test vectors |
| **Stage 1b** | |
| `port/src/PortData.cpp` | the data diet: chunked parse without revert copies, slim missions (bodies re-read from the data files when needed), the sprite table (`assets/sprites.tsv`, with the true number of frames) instead of image discovery, collision masks from the table: the outline of every frame for the moving ships and asteroids in use (`LoadMasks`), the first frame's for the rest |
| `port/src/PortRender.cpp`, `port/src/BlitRef.cpp` | the software renderer: ES's shader classes call `PortRender` hooks; they become blitter commands; `BlitRef` is the bit-exact reference blitter (integer only, 800x600 RGB555; command format at the top of `BlitRef.cpp`) |
| `tools/floatport.py` | generates the `float` port in `gen/float/` (`double` → `float`, except money, file formats and dates; see its KEEP and PATCHES lists). `FLOAT=1` builds from there |
| `port/src/PortAlloc.cpp` | small-object pool behind `operator new`: 1 KB pages of one size class each (8-byte steps up to 256 B) in a 256 KB arena, switched on after loading (`--no-pool` keeps `malloc`) |
| `tools/sweep1b.sh` | the Stage 1b gate runs on an LTO build: fight 10, Sol, Sol with ship caps 24 and 20, idle, fight 30, profiles. Environment: `PGO=use`, `EXTRA="--record"`, `SUFFIX=_rec` |
| `tools/pgo.sh` | profile-guided build: instrumented build, training runs (other scenarios and seeds than the gates), final build |
| `tools/drift.sh` | `float` against `double`: fight outcomes for N seeds, side by side |
| `tools/blitref/replay.cpp` | PC build of the reference blitter: replays `frame_NNNNN.cmd` files and checks them against the frames the game run wrote |
| `tools/bmp2png.py` | frame BMPs (16-bit) to PNG |
| **Stage 2** | |
| `src/` patches for speed | exact savings, listed in `../stage2-results.md` §3.3 and §4.3: `Outfit.cpp`, `ProjectileList.h`, `CollisionSet`, `AsteroidField`, `Mask`, `AI`, `CargoHold`, `Confusion`, `Minable`, `BatchDrawList`, `Radar`, `Information`, `Interface`. All inside `#ifdef ES_ESLITE`; `patches/es-v0.11.4-eslite.diff` has every line |
| `port/src/PortCheck.cpp` | `--check`: runs the old collision, mask, attribute and asteroid code next to the new one and stops at the first difference; `--hash`: a hash of the whole game state and of the drawing commands after every step |
| `tools/build_sim.sh` | firmware for the simulated CPU, with `--snapshot` |
| `tools/pgo.sh <tag> rv32fc 1 train` | the profile-guided build stops after the training runs |
| `tools/relayout.sh`, `tools/ltokeep/` | final build in two halves. `compile <build> <build with the profiles> [options]` refreshes `gen/float`, generates the code and keeps the link-time objects; `link <build> [order file]` links them with the functions in a chosen order |
| `tools/order-opt7.txt` | the function order of the current firmware `rv32fc-float-opt7`, found by `../sim/cache/layout.cpp` |

| **Stage 3d: the playable game** | results: `../stage3-results.md` §6 |
| `game/game.cpp`, `game/Script.cpp` | the program around ES's own screens: events, 60 steps per second, sounds, reloading the memory; scripts that play it (`game/scripts/*.txt`, commands at the top of `Script.h`) |
| `game/card-readme.txt` | becomes `ESLITE/README.TXT` on the card: what this version changed, and the keys |
| `port/include/PortPace.h` | how many game steps go into a picture, so that the game never runs slow and one late picture does not make the next one late. Test: `tools/pacetest.cpp` |
| `port/include/PortCut.h` | the same picture with less work for the blitter: small boxes for ring segments; nothing is drawn that a large panel hides. Test: `tools/cuttest.cpp`, and `--cut` of the emulator |
| `port/src/PortCore.cpp` | the game on the core: input devices, clock, the log line every 10 seconds |
| `port/src/PortStick.cpp` | the joysticks and the player's choices for them (Preferences, J): port, what each direction and button does, a second set of four while one button is held (option "Button to hold", at first button 2, because Mega Drive pads have only two buttons on the dock), pointer or selection in menus. `Shared()` sorts out button 3 on the first dock. Kept in `keys.txt` |
| `port/src/PortStore.cpp`, `port/src/Audio.cpp`, `port/src/PortPack.cpp` | pictures and sounds from the card when they are needed (the smallest wanted picture first); 16 voices; saved games packed in memory |
| `tools/art/mkart.cpp`, `tools/mksound.py`, `tools/mergeart.sh` | make `ART.PAK` from the images and sounds of an installed Endless Sky 0.11.4. A moving picture gets as many evenly spaced frames as fit into 256 KB; stars, clouds and planets that do not fit stay still. The game counts with the true frames and looks up the stored one (`PortRender.cpp`) |
| `tools/mkgame.sh`, `tools/mkgame.py` | the finished game memory and all files for the card, also as a card image |
| `tools/gamebuild.sh train NAME`, then `use NAME` | the trained game build, about 3 minutes. Do not change the sources in between |
| `tools/gameorder.sh NAME`, `tools/orderld.py` | the best order of the hot functions for that build (traces, search, linking again, check), about 2 minutes |
| `tools/fastbuild.sh` | a quick build without training, for tests |
| `tools/mksaves.py`, `tools/cardsaves.py`, `tools/savetest.sh` | the empty file for saved games, and `--show FILE` lists what is in one; the same file taken out of or put into a card image; the test of saving with power cuts and bad cards |
| `tools/coretest.sh`, `tools/alltests.sh`, `tools/tenbattles.sh` | one script / all scripts / eight different 10-ship battles, played from a card image in the emulator of the core (`../board/emu`) |
| `tools/randomtest.sh` | random keys, clicks and drags on every screen, on a PC version that checks every read of a list; hundreds of plays per minute. Run it after each change of `src/`: `randomtest.sh build`, then `randomtest.sh 1 700` and `randomtest.sh scripts lists info random1` |
| `tools/play.sh` | a script in QEMU; `--check yes` runs the old and the new way of every saving side by side |

## Build and run (PowerShell, in the repository's folder)

```powershell
docker build -t gamecore-stage1 docker
```

```powershell
docker run --rm -v "${PWD}:/work" -w /work/eslite gamecore-stage1 bash -c "make VARIANT=rv32d -j16; gcc -shared -fPIC -O2 -I/opt/qemu/include `$(pkg-config --cflags glib-2.0) tools/insnmark/insnmark.c -o tools/insnmark/insnmark.so"
```

The file index `build/eslite-index.txt` is already built. The container has no git, so rebuild it on the host, in Git Bash: `sh eslite/tools/make_index.sh upstream/endless-sky eslite/build/eslite-index.txt`.

```powershell
docker run --rm -v "${PWD}:/work" -w /work/eslite gamecore-stage1 bash tools/run.sh myfight rv32d 1 icache=32768 iways=2 dcache=16384 dways=2 -- --scenario fight --ships 10
```

```powershell
python -I tools/analyze.py results myfight
```

Variants: `rv32d` (rv32imfd, hardware double: stands in for ES ported to `float`), `rv32f` (rv32imf: doubles in software, ES as it is), `rv32dc` (plus compressed instructions), `rv32fc` (rv32imfc, for the `float` port), `OPT=-Os TAG=-Os`, `native` (x86-64, debugging). Make switches: `FLOAT=1` (the `float` port from `gen/float/`), `PGO=gen|use` (see `tools/pgo.sh`).

Stage 1b (PowerShell, in the repository's folder): the profile-guided `float` build and its gate runs, with and without building blitter command lists:

```powershell
docker run --rm -v "${PWD}:/work" -w /work/eslite gamecore-stage1 bash -c "bash tools/pgo.sh -float-pgo4 rv32fc 1; PGO=use EXTRA=--record SUFFIX=_rec bash tools/sweep1b.sh -float-pgo4 rv32fc 1"
```

Rendered frames: add `--render /work/eslite/results/<dir> --render-every N` to a run (it rasterizes every drawn frame for the statistics and writes every Nth: `frame_NNNNN.bmp` and `.cmd`, plus `textures.tsv`, `texture_N.a8`, `swizzles.tsv`, `stars.bin`). Then `python -I tools/bmp2png.py results/<dir>/frame_00000.bmp`, and the replay check:

```powershell
docker run --rm -v "${PWD}:/work" -w /work/eslite gamecore-stage1 bash -c "mkdir -p /tmp/replay; g++ -O2 -std=c++17 -Iport/include tools/blitref/replay.cpp port/src/BlitRef.cpp -o build/blitref-replay; build/blitref-replay results/render_f10"
```

Benchmark options added in Stage 1b: `--ship-cap N` (no new fleets once the system has N ships), `--record` (build blitter command lists while drawing), `--render DIR`, `--render-every N`, `--sprites FILE` (sprite table), `--write-sprites FILE` (write it, from a `--no-diet` run), `--no-diet`, `--check-diet` (compare slim and full missions on every offer), `--scenario missions` (offer missions on every planet), `--exclude a,b` (skip data folders, e.g. the alien regions), `--seed N`.

Added for Stage 2d: `--half-art` (space art at half size), `--render-commands DIR` (write every frame's command list and, at the end, the tables, without rasterizing; much faster than `--render`). `-DES_HW` makes `PortRender.cpp` write the lists of the core's own blitter (`gfx/rtl/blitter.sv`), give textures and palettes their place in memory, and drive the picture registers; without a chip around it, it only fills the buffers. Pass it as `XOPT=-DES_HW` to `tools/pgo.sh` and `tools/relayout.sh`; `XRUN=` adds options to the training runs. `../chip/sim/firmware.sh` builds both versions.

Options added with the CPU savings (2026-12-15; see `../stage1b-results.md` §8). The first four switch exact savings off, to compare against ES's own behaviour; the others change the picture and are for measurements:
- `--all-lists`: build the draw lists in every step, not only before a drawn frame.
- `--no-pool`: no small-object pool (`port/src/PortAlloc.cpp`); every `new` goes to `malloc`.
- `--no-text-cache`: draw every string glyph by glyph (also turns the message blocks off).
- `--no-text-blocks`: cache message text word by word, not one block per message.
- `--hide radar,status,messages,hud,escorts,minimap,ammo,labels,targets`: leave those parts of the flight screen out, to price them.
- `--hud-every N`, `--radar-every N`: draw the HUD panel or the radar in one frame of N and repeat its commands in the others.

The current firmware (Stage 2), inside the container `gamecore-stage2`, folder `/work/eslite`, about 12 minutes with `J=8`:

```bash
python3 -I tools/floatport.py
bash tools/pgo.sh -float-pgo7 rv32fc 1 train
bash tools/relayout.sh compile rv32fc-float-opt7 rv32fc-float-pgo7 -fno-unroll-loops -fno-peel-loops -fno-tracer -fno-unswitch-loops -fno-split-loops -fno-ipa-cp-clone
bash tools/relayout.sh link rv32fc-float-opt7 tools/order-opt7.txt
```

The order file belongs to this source. After larger changes make a new one: traces with `FW=<build> bash ../sim/cache/run.sh`, symbols with `../sim/cache/syms.sh <elf>`, then the search in `../sim/cache/layout.cpp`.

The playable game (Stage 3d), inside a container of `gamecore-stage1` with its working copy in `/b/eslite` and `ART.PAK` in `/b/art`:

```bash
J=12 bash tools/gamebuild.sh train -h6 && J=12 bash tools/gamebuild.sh use -h6
J=12 bash tools/gameorder.sh -h6 60
bash tools/alltests.sh rv32fc-h6      # EMU=/b/emu5-new AS=-new: with the core that draws smoothly (a script around /b/emu5 with --core 26122901)
bash tools/savetest.sh rv32fc-h6
bash tools/tenbattles.sh rv32fc-h6
# A small repair only: do not train again, or the battles may get slower by chance. Copy build/pgo-data/rv32fc-<old>-train to rv32fc-<new>-train (also in the
# files' names), gamebuild.sh use, then link with orderld.py and tools/order-<old>.txt as at the end of gameorder.sh. All of it: J=12 bash tools/gamerepair.sh -h6 -h7
bash tools/settingskeep.sh rv32fc-h8      # changed settings, keys and sound sliders live on after a second pilot and after switching off (one minute)
bash tools/fighttest.sh rv32fc-k2         # fights of exactly 24, 18 and 12 warships: pictures per second (one minute)
S=Ascella bash tools/limittest.sh rv32fc-k2 "24 12"   # a system's own traffic with a limit on ships, 4 x 3 minutes for each limit (two minutes)
S=Ascella A=0 bash tools/limittest.sh rv32fc-l2 24    # the same with the setting "Asteroid fields": 2 on, 1 mineable only, 0 off
bash tools/samegame.sh rv32fc-k2 rv32fc-l2 rockhash1 rockhash2 battle   # do two versions play exactly the same game? (one minute)
CHECK=1 bash tools/randomtest.sh 1 24     # random plays with the original code next to every exact shortcut
bash tools/greyedtest.sh                  # the settings that do nothing here are grey and cannot be changed (PC version from randomtest.sh build)
bash tools/joytest.sh rv32fc-j4           # a joystick with bad contacts, short touches and opposite directions at the pins of the core (needs /b/emu8, the emulator with the timer)
python3 tools/settingstest.py             # which of the 65 settings that can be changed do something (PC version from randomtest.sh build; 3 minutes)
python3 tools/slidertest.py               # do the sound sliders work (emulator with --wav; 3 minutes)
EMU=/b/emu8 bash tools/savetest.sh rv32fc-j4  # power cuts and bad cards while saving; from emu7 on the emulator also objects to a stop command while the card is busy
EMU=/b/emu9 bash tools/cardfail.sh rv32fc-m1  # 17 ways a card can fail while it is written or read (lost state, busy too long, taken out, another card, its controller crashed); one minute. Run it after each change of ../soft/sd.c
bash tools/escapetest.sh rv32fc-h8        # Escape on a planet while the mouse moves: the menu must open once (real keyboard and mouse bytes in the emulator)
TITLE="ENDLESS SKY LITE, HUMAN SPACE" bash tools/mkgame.sh rv32fc-i4 play        # the card files: /b/card/play. SAVES.DAT goes to ../board/savefile-only-once, not into playcard
```

## Licence

The ES files in `src/` and the port files derived from ES files are GPL-3.0-or-later, as Endless Sky. `port/src/syscalls.c`, `port/src/softfloat_fast.c`, `port/src/BlitRef.cpp`, `port/src/PortAlloc.cpp`, `port/include/PortAlloc.h`, `tools/insnmark/insnmark.c` and `tools/blitref/replay.cpp` are CC0. ES-lite measures ES; it is not a release of the game.
