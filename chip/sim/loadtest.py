#!/usr/bin/env python3
"""USB link under load (Windows, against a simulated board: board.sh run PORT card=IMAGE): loadtest.py PORT, or loadtest.py usb = the real board (user's OK needed, audible)
All 16 sound channels play as fast as they can, the SD card is copied into memory, the CPU writes and compares: meanwhile the PC writes and reads blocks.
In the cores eslite_a1 and a2 a byte from the PC could be shifted by one bit while sound played (found 2026-12-23)."""
import os, random; from simlib import *
real = sys.argv[1] == "usb"; b = es.Board(es.usb() if real else es.sim(int(sys.argv[1])), not real); b.start(); c = b.ch; T = 0x1D68000; random.seed(4); bad = n = 0
b.call(19, 0, T, 16000); N = 60 if not real else 250
for i in range(16): b.call(19, 1, i, 767000, (8 | 8 << 16) if not real else (2 | 2 << 16))
def blocks(k, what):
    global bad, n; w = 0
    for i in range(k):
        d = random.randbytes(random.choice((32, 32, 64, 200))); a = 0x1D50000 + random.randrange(0, 60000, 4); d += bytes(-len(d) % 4); b.write(a, d); r = b.read(a, len(d)); w += r != d; n += 1
    print("%-46s %d blocks, %d wrong" % (what, k, w)); bad += w
blocks(N, "sound on 16 channels"); print("channels playing: %04x" % b.call(19, 9)[5])
card = b.call(13, 1, 0)
if card[10]: b.post(16, card[5], 512, 0x100000, 0); blocks(N, "sound, SD card and CPU at the same time"); r = b.call(16, card[5], 64, 0x100000, 0); bad += bool(r[0] or r[3]); print("then the card in the background: error %d, memory errors %d, CPU %.1f %%" % (r[0], r[3], r[2] / 10))
b.post(4, 0x200000, 0x280000, 5, 1); blocks(N, "sound and the CPU writing without a pause"); r = b.call(5, 0x200000, 0x280000, 5, 1); bad += r[0]; print("memory written meanwhile: %d errors" % r[0])
for i in range(16): b.call(19, 2, i)
p = b.call(19, 9)[5]; print("channels playing after the stop: %04x" % p); print("LOADTEST", "FAILED" if bad or p else "passed"); sys.exit(bool(bad or p))
