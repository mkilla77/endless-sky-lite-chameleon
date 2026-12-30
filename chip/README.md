# The whole chip (Stage 2, step 2d)

The complete ES-lite core for the Chameleon V2: CPU, memory unit, graphics, sound and devices, with the real pins. Results and gate: `stage2-results.md` (private notes) §6. It runs on the real board since step 3a; the version in this folder is `eslite_a5` (build 26123001: SDRAM at CAS 2, reads the clock chip), made 2026-12-30 and not on the board yet (`stage3-results.md` (private notes) §6.20). Tested on real hardware: `eslite_a4` (26122901) of release 1.0; its sources: tag `v1.0`. Tools for the board: [../board/README.md](../board/README.md).

| File | What it is |
|---|---|
| `rtl/chip.sv` | the chip without PLL and board pins; the simulation runs exactly this |
| `rtl/cpumem.sv` | memory unit between the CPU's caches and the SDRAM: merging store buffer, one code line read ahead, boot ROM, I/O bus, extra port for sound, USB and SD card |
| `rtl/spi.sv` | SD card: SPI and the copy unit. It fetches up to 127 blocks into memory by itself, checks each block's CRC-16 and leaves the CPU free. The core can only send what a program tells it to. Only the game contains write commands, for one file ([../soft](../soft/README.md)); `sim/savechip.sh` tests them on the complete chip with six kinds of cards |
| `rtl/io.sv` | registers and small devices: PS/2, timer, interrupts, joysticks, keys. **The register map is in its header comment** |
| `rtl/audio.sv` | 16 channels of 16-bit samples from SDRAM, own speed and volume each, 48 kHz, two sigma-delta outputs |
| `rtl/usblink.sv` | link to the Chameleon's USB micro: the PC reads and writes memory, stops the CPU, starts another slot. Reads with address bit 30 are answered by the chip itself (name, build, microseconds, state) |
| `rtl/ramphase.sv` | moves the SDRAM chip's clock while running, in steps of 0.31 ns (register 50) |
| `board/eslite_top.vhd`, `clocks.v` | top level with the Chameleon's pins; one PLL for all clocks |
| `board/chameleon*.vhd` | Peter Wendrich's board files (LGPL), unchanged copies |
| `board/chip.sdc`, `pins.qsf` | timing constraints, SDRAM pins included; pin locations |
| `rom/` | boot program (2 KB block RAM): test picture, checks it in memory, then starts `ESLITE.BIN` from a FAT32 card (`card.c`) or waits for a program over USB. 1,736 bytes used. File format and answers: `card.c`, `boot.S` |
| `sim/` | the simulations below |

The graphics blocks are in `../gfx/rtl`, the CPU is `../cpu/gen/VxP.v`.

## Clocks

100 MHz CPU, blitter and devices; 133.3 MHz SDRAM at CAS 2 since `eslite_a5` (`CL` in `chip.sv`; the Chameleon's programmer's manual allows CAS 2 up to 133 MHz; CAS 3 before, still possible); 40 MHz pixels. They count as unrelated: every crossing is a FIFO or a two-step synchroniser. The SDRAM chip gets its own clock output, 2.5 ns early (the PLL moves in steps of 0.31 ns).

## Rules for software

- I/O registers take whole words only. A write to I/O waits until all earlier stores are on their way to the SDRAM, so "write the list, then start the blitter" needs nothing else.
- The data cache does not see what the USB link or the SD card's copy unit writes to memory. Throw the cache away first (`.word 0x0000500F`).
- To start a program over USB: write it anywhere except the boot page (0xFF00-0xFFFF), the start address to 0xFF44, a value for a0 to 0xFF48, and the word "ESGO" to 0xFF40 **last**. The boot page is described in `rom/boot.S`; `board/es.py` does all this.
- **The flash chip cannot be selected:** its line is fixed in `board/eslite_top.vhd`, and the chip has no output for it.
- **The clock chip (NXP PCF2123) can only be read** (since build 26123001): bit 10 of register 48 selects it if bit 8 (the card) is 0. The first bit after that is always sent as 1, which makes every command a reading one, whatever the program sends; `sim/devtest.sh` tries it. It shares its lines with the card, so ask it only between two uses of the card: `../soft/clock.c`.
- `PHASESEL` in `board/clocks.v` names the PLL **output** whose clock moves (output + 2, so 5 for the SDRAM chip's clock), not the physical counter of the fit report: Quartus translates it. `syn/pllcheck.py` works out from the compiled netlist which clock really moves; `syn/chip.py` writes "WRONG CLOCK MOVED" into the results if it is not the right one.
- Sound: read register 80 and wait until bit 16 is 0 before the next value for a channel.
- The SD card, FAT32, text, input and sound are ready as C code in [../soft](../soft/README.md).
- The boot program reads the card at every start. If the PC wants the board for itself it writes "STAY" to 0xFF4C before it stops the CPU (`es.py` does); the left button held down does the same.
- Reading the interrupt register (1C) clears the picture and timer bits.

## Simulations (work container, see [../gfx/README.md](../gfx/README.md))

- `sim/memtest.sh`: random loads, stores, code reads, I/O and extra-port traffic through the memory unit and the real controller, checked against a plain memory. `CL=2` in front of this script tests CAS 2; `sim/build.sh NAME -GCL=3` builds the joint simulation with the older setting.
- `sim/devtest.sh`: the whole chip with its boot ROM. A program arrives over the USB link and tries SPI, PS/2, timer, sound, joysticks and keys; the results are read back over USB.
- `sim/stoptest.sh`: stops the CPU from the PC at thousands of random moments; it must start again every time, with right data.
- `sim/board.sh`: the whole chip as a simulated board on a network port; `board/es.py --sim` talks to it with the real USB frames.
- **The joint simulation:** the game's firmware on the whole chip.
  1. `sim/firmware.sh` builds the firmware that writes the blitter's own command lists (`-DES_HW`) and the same source with lists for the PC reference.
  2. `sim/build.sh` builds the bench, `sim/run.sh snap "f10a vold"` makes snapshots of the running game and the reference's lists.
  3. `sim/run.sh run tb <tag> "f10a vold"`, then `sim/summary.sh <tag>`. One second of the game takes about 4 minutes; a part (2.5 s) about 10.

What the joint simulation compares: every finished picture in memory with `BlitRef`'s picture, every pixel that leaves the chip, the instruction count of every game step and the game state with QEMU, and every SDRAM command with the chip's timing rules.

- `sim/board.sh run PORT card=IMAGE`: the same board with an SD card, PS/2 keyboard and mouse (`sim/devices.h`): SDHC or older cards, slow answers, wrong checksums, a card that dies. `sim/mkimage.sh` makes the card image, `sim/loadtest.py PORT` loads the USB link, sound, card and CPU at the same time. `sim/stopread.py PORT` stops the program in the middle of card reads.

What the joint simulation does not do: textures and palettes appear in memory in no time, and the game's system calls are answered by the bench.

## Compile

On Windows: `python syn/chip.py --seeds 1,2,3,4,5,6,7,8 --jobs 4 --tight 0.6` (8-9 minutes for four seeds at a time). `--tight` makes the fitter aim 0.6 ns better than needed on the CPU clock; the timing analysis stays the normal one. `--cl 2` compiles for CAS 2. **Not every seed reaches 100 MHz: 3 and 6 of ten did in the last run (2026-12-30, `chipn1`)**, so take one whose summary shows no negative slack. Any change of the source changes which seeds pass; results in `syn/chip_results.tsv`. `python syn/flashfile.py <run> <name>` then makes the flash file and checks it, paths in `syn/work/chip*_s*/out`.
