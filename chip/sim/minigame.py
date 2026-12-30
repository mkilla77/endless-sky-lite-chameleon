#!/usr/bin/env python3
"""Work container: compiles minigame.c and makes F10A.GAM from it with board/mkcard.py's own code (minigame.py OUT). The expected state is computed here."""
import os, struct, subprocess, sys, types
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(H, "..", "..", "board")); import mkcard
P = "riscv-none-elf-"; run = lambda *a: subprocess.run(a, check=True, capture_output=True, text=True).stdout
run(P + "gcc", "-march=rv32im_zicsr", "-mabi=ilp32", "-O2", "-nostdlib", "-ffreestanding", "-mno-relax", "-Wl,-Ttext=0x10000", "-Wl,-N", "-Wl,--build-id=none", os.path.join(H, "minigame.c"), "-o", "/tmp/mg.elf"); run(P + "objcopy", "-O", "binary", "/tmp/mg.elf", "/tmp/mg.bin")
sym = {l.split()[2]: int(l.split()[0], 16) for l in run(P + "nm", "/tmp/mg.elf").splitlines()}; code = open("/tmp/mg.bin", "rb").read(); code += bytes(-len(code) % 4)
marks = [(0x10000 + 4 * i, w >> 20) for i, w in enumerate(struct.unpack("<%dI" % (len(code) // 4), code)) if w & 0xFFFFF == 0x2013 and w >> 20 in (10, 13)]
big = [1, 2, 3] + [0] * 4093; steps = []
for i in range(6):
    h = i
    for k in range(4096): big[k] = big[k] + i & 0xFFFFFFFF; h = h * 31 + big[k] & 0xFFFFFFFF
    steps.append("S %d %08x" % (i, h))
j = dict(what="a very small game for the simulation", blocks=[dict(at=0x10000, pos=0, len=len(code)), dict(at=0x1F64C00, pos=0, len=1024)], gp=0, a0=0, pc=sym["_start"], brk=0x200000, hwRun=sym["hwRun"], marks=marks, steps=steps)
open(sys.argv[1], "wb").write(mkcard.game(j, code)); print(len(code), "bytes,", len(marks), "marks,", steps[-1])
