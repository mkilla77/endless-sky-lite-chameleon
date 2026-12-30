# Building

Everything except the FPGA core is built in Docker. Commands for PowerShell in the repository's folder.
The main branch holds version 1.1; the sources of 1.0 are under the tag `v1.0`.

## 1. Endless Sky 0.11.4 and the tools

```powershell
git clone --depth 1 --branch v0.11.4 https://github.com/endless-sky/endless-sky upstream/endless-sky
```

```powershell
docker build -t gamecore-stage1 docker
```

The image holds GCC 15.2 for RISC-V and QEMU (4.4 GB, built once).

## 2. The game program

```powershell
docker run --rm -v "${PWD}:/work" gamecore-stage1 bash /work/eslite/release/build.sh
```

One to three minutes. It writes `eslite/build/final/game.elf` and compares it with the checksum of the release. The build uses stored training data
(`eslite/release/profiles-n1.tar.gz`) and a stored order of the functions, so the result is the same byte for byte.

After your own changes the checksum differs, of course. After larger changes train again: `eslite/tools/gamebuild.sh` and `gameorder.sh`,
explained in [eslite/README.md](../eslite/README.md).

## 3. The card's files

The updater makes them from an installed Endless Sky 0.11.4 or downloads the newest release, and tests them in the emulator of the core:

```powershell
python updater/updater.pyw
```

Without a window, into any existing folder:

```powershell
cd updater; python -m eslup C:\some\folder --installed "C:\Path\To\Endless Sky"
```

Only if a future release of Endless Sky lacks a picture the program needs, the updater takes it from the game's own `ART.PAK`: then put that file from the
game's download into `eslite/assets/art/`.

`GAME.GAM` differs a little each time (clock and process number of the loading run); `ART.PAK` and `DATA.PAK` are always the same.
The empty file for the pilots: `python eslite/tools/mksaves.py SAVES.DAT`.

## 4. The core

Needs Quartus Lite 18.1 with Cyclone 10 LP. Put its `bin64` folder into the variable `QUARTUS_BIN`. The generated processor (`cpu/gen/VxP.v`) and
the boot program (`chip/rom/rom.hex`) are in the repository.

```powershell
python syn/chip.py --seeds 6 --tag n1 --phase -2187 --tight 0.6 --keep
```

About 5 minutes. This is the compile of the core in release 1.1 (`chipn1_s6`); other seeds often miss a clock. `python syn/flashfile.py chipn1_s6 eslite_a5` checks it and
makes the flash file. To generate the processor again: image `gamecore-stage2`
(`docker/Dockerfile.stage2`), then `cpu/gen.sh vex "name=VxP early=1 fpufast=1 fpushort=1"`.

`board/flash.py` is the author's own safety net for flashing (only slots 9 and 10, reads everything back). Look at its rules before you use it.
