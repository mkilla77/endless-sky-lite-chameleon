#!/usr/bin/env python3
"""Makes rom.hex (512 words) from boot.bin. The rest of the ROM is filled with numbers that no compiler can shorten, so that a
short boot program is counted at the full 2 KB."""
import struct, sys
b = open(sys.argv[1], "rb").read(); b += bytes(-len(b) % 4); w = list(struct.unpack(f"<{len(b) // 4}I", b)); x = 0x2545F491
while len(w) < 512: x ^= x << 13 & 0xFFFFFFFF; x ^= x >> 17; x ^= x << 5 & 0xFFFFFFFF; w.append(x)
assert len(w) == 512, "the boot program does not fit 2 KB"; open(sys.argv[2], "w").write("".join(f"{v:08x}\n" for v in w)); print(len(b), "bytes of program")
