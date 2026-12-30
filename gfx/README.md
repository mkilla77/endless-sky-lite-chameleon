# Graphics blocks (Stage 2, step 2c)

SDRAM controller, 800x600 scan-out and blitter of the ES-lite core, in SystemVerilog. Results and gate: `stage2-results.md` (private notes) §5. It runs on the real board since December 2026.

| File | What it is |
|---|---|
| `rtl/sdram_ctl.sv` | SDRAM controller: 5 ports, banks interleaved every 64 bytes, burst length 2, auto-precharge, CAS 3 (parameter `CL`; the 2c results were made with CAS 2). Since step 2d: a write can run downwards through memory, and every output has its own last register for the pin (one clock more until the data comes) |
| `rtl/scanout.sv` | 800x600 at 60 Hz, 16 bits per pixel, one block RAM between memory and screen |
| `rtl/blitter.sv` | the blitter. **The command format is in its header comment** |
| `rtl/gfx_top.sv` | the three together, CPU ports open. The whole chip is in [../chip](../chip/README.md) |
| `rtl/ram2.sv`, `sfifo.sv`, `afifo.sv` | block RAM, FIFO, FIFO between two clocks |
| `sim/translate.h` | what the game's driver has to do: tile the textures, build palettes, turn `BlitRef` commands into the hardware's |
| `sim/sdram_model.h` | an SDRAM chip that checks every timing rule |
| `sim/tb.cpp` | test bench: stored frames, random pictures, random memory traffic |
| `tools/stats.py`, `tools/scale.py` | what the stored frames ask of a blitter |

## Rules for the driver

- Textures are 8 bits per texel in tiles of 8 x 4 texels; one tile is one 32-byte line. Palettes are 1 KB, aligned to 1 KB. The frame buffer is aligned to 64 bytes.
- Boxes must be clipped to the screen and must not be empty. A ring's box must be its bounding box (at most 724 pixels in radius).
- Start each frame with `OP_CLEAR` instead of a full-screen `OP_FILL`: a piece of 32 pixels gets its background only when something is drawn there first, or at the end.
- `OP_STARPARAM` and palettes share one memory: send the star parameters again after a sprite with a palette.
- **Smooth drawing** (mode bit 7, since 2026-12-29): four samples per pixel for boxes with a colour or a palette, soft edges for rings. Four clocks per pixel instead of one, so the game limits the pixels per picture (`SMOOTH_MOST` in `PortRender.cpp`). The steps of A and B must be multiples of 8. Cores before build 26122900 do not know it. Test: `build.sh smooth`, `tb fuzz`, and `frames.sh smooth half=1 smooth=1`.
- Do not shrink a sprite more than 23 times: its coordinates would overflow 32 bits. `Translate::fits` checks this.
- A coverage sprite (`M_A8`) with an alpha below 256 is not bit-exact, because the CPU multiplies colour and alpha first. The game does not draw any.

## Run it

In the work container (`docker run -d --rm --name gc-work --cpus 8 -v "${PWD}:/work" gamecore-stage2 sleep 6h`):

- `gfx/sim/build.sh std`, then `gfx/sim/frames.sh std mclk=133.3` compares all 28 frames, with scan-out and the CPU traffic of `sim/results/p90_*` running (rates per scenario are in `frames.sh`; the bench prints what it reached). Options: `clk=` (blitter MHz), `mclk=` (SDRAM MHz), `cpu=0`, `lazy=0`, `half=1` (space art stored at half size).
- `/tmp/gfx/std/tb fuzz frames=500 seed=1`: random pictures against `BlitRef`. `/tmp/gfx/std/tb random ms=40`: memory traffic alone.
- `gfx/sim/build.sh stats +define+STATS -Wno-BLKSEQ -Wno-BLKANDNBLK`: the same bench, prints where the blitter's clocks go.

On Windows: `python syn/gfx.py --seeds 1,2,3,4 blitter sdram_ctl scanout gfx_top` (Quartus, size and Fmax, no flash file); results in `syn/gfx_results.tsv`.
