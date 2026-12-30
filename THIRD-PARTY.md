# Other people's work in this repository and in the release

| What | Where | By | Licence |
|---|---|---|---|
| Endless Sky 0.11.4, program | `eslite/src/`, parts of `eslite/port/`; `GAME.GAM` in the release | Michael Zahniser and the Endless Sky contributors | GPL-3.0-or-later ([LICENSE](LICENSE)) |
| Endless Sky 0.11.4, data, pictures, sounds | only in the release: `DATA.PAK`, `ART.PAK`, `GAME.GAM`; and the pictures in `docs/img/` | see `COPYRIGHT.TXT` and `CREDITS.TXT` on the card | mostly CC BY-SA 4.0, also CC0, public domain, CC BY-SA 3.0, CC BY; per file in `COPYRIGHT.TXT` |
| VexRiscv | `cpu/patched/`, `cpu/gen/VxP.v`; the core | SpinalHDL contributors | MIT ([LICENSES/VexRiscv-MIT.txt](LICENSES/VexRiscv-MIT.txt)) |
| Chameleon V2 board files | `chip/board/chameleon*.vhd`; the core | Peter Wendrich (pwsoft) | LGPL-3.0-or-later ([LICENSES/LGPL-3.0.txt](LICENSES/LGPL-3.0.txt)) |
| newlib | inside `GAME.GAM` and `ESLITE.BIN` | Red Hat and others | several free licences ([LICENSES/newlib.txt](LICENSES/newlib.txt)) |
| libgcc, libstdc++ | inside `GAME.GAM` and `ESLITE.BIN` | Free Software Foundation | GPL-3.0 with the GCC Runtime Library Exception ([LICENSES/GCC-exception.txt](LICENSES/GCC-exception.txt)) |

**What was changed (December 2026):** Endless Sky's source runs without an operating system, counts in single precision, draws with the core's
own graphics chip, has faster ways to the same results, leaves out the alien regions and saves into one file on the card. Every changed
line: `eslite/patches/es-v0.11.4-eslite.diff`. Pictures were made half as large with 256 colours each, sounds were converted. VexRiscv's data
cache and floating-point unit got options for shorter waits (`cpu/patched/`).

**Source of the release:** this repository at the release's tag, and Endless Sky at its tag
[v0.11.4](https://github.com/endless-sky/endless-sky/tree/v0.11.4) for the data, pictures and sounds.
