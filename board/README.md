# Tools for the real board

Python 3 on Windows, nothing to install. They talk to the Chameleon over USB.

| File | What it does |
|---|---|
| `es.py` | finds the core and reads from it: `status`, `log`, `watch` (does a core load, run or stand still?), `shot x.bmp` (screenshot). It cannot flash anything. The test kit's commands (`memtest`, `card`, `input`, `sound`, ...) only work with the kit on the card. `es.py --help` |
| `awake.pyw` | keeps the USB connection open, so that a start from the Chameleon's menu does not wait. Sends nothing. `install_awake.ps1` starts it with Windows |
| `flash.py` | careful flashing: only slots 9 and 10, card out, slot empty or with one of our cores, everything read back and compared. Set `CHACOCMD` to the path of iComp's `chacocmd.exe` |
| `chamhid.py` | the USB connection itself. Only harmless commands: it refuses flash, reset and core starts |
| `flash/` | the finished core |
| `play/` | `ESLITE.BIN`: the program that loads the game from the card |
| `kit/`, `scenes/`, `mkcard.py`, `sdprobe/` | the test kit for a new board or core, and a card test that only reads |
| `emu/` | a fast emulator of the core for Linux: plays a card image, with the chip's timing (`--timed 1.09`). Options at the top of `emu.cpp` |
| `test_*.py` | tests of these tools without a board |
