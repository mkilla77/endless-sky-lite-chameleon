#!/usr/bin/env python3
"""Puts the board's test data together (work container, needs /tmp/ref and the end snapshots, see build.sh): pack.py scene <name> | pack.py frames
A .pak file is "ESPK", the length of a JSON text, the text (addresses, checksums, expected results), then the data."""
import json, re, struct, subprocess, sys
SNAP = "/work/chip/sim/snapb/"; ELF = "/work/eslite/build/rv32fc-float-hw8/eslite.elf"; SYM = "/work/chip/sim/snap/symbols.txt"; PACK = "/tmp/pack"; HERE = "/work/board/scenes/"
WHAT = {"f10a": ("fight with 10 ships, steps 60-209", 60), "sola": ("Sol system with 24 ships, steps 600-749", 600), "idle": ("quiet flight, steps 60-209", 60)}
def write(name, j, blobs):
    t = json.dumps(j).encode(); open(HERE + name + ".pak", "wb").write(b"ESPK" + struct.pack("<I", len(t)) + t + b"".join(blobs)); print(name + ".pak", 8 + len(t) + sum(map(len, blobs)), "bytes")
def run(*a): print(subprocess.run([PACK, *a], check=True, capture_output=True, text=True).stdout.strip())
if sys.argv[1] == "scene":
    n = sys.argv[2]; what, warm = WHAT[n]; first = (warm + 1) // 2; run("scene", "/tmp/end_%s.snap" % n, SYM, "/tmp/ref/" + n, str(first), "75", "/tmp/pk_" + n); f = open(SNAP + n + ".snap", "rb"); h = struct.unpack("<6I", f.read(24)); blobs = []; blocks = []; pos = 0
    for _ in range(h[5]):
        a, k = struct.unpack("<2I", f.read(8)); d = f.read(k); d += bytes(-len(d) % 4); a &= 0x1FFFFFF; assert not a & 3; blocks.append(dict(at=a, pos=pos, len=len(d))); blobs.append(d); pos += len(d)
    d = open("/tmp/pk_" + n + ".art", "rb").read(); blocks.append(dict(at=0x1F64C00, pos=pos, len=len(d))); blobs.append(d); sym = {x.split()[2]: int(x.split()[0], 16) for x in open(SYM) if len(x.split()) == 3}
    dis = subprocess.run(["riscv-none-elf-objdump", "-d", ELF], capture_output=True, text=True).stdout; marks = [(int(m[1], 16), int(m[2], 16) >> 20) for m in re.finditer(r"^\s*([0-9a-f]+):\s+([0-9a-f]{3}02013)\s", dis, re.M)]
    # the simulation's times, from the marks: between the first mark after a picture's end and the end of the next picture (as board/es.py counts them)
    M = [(int(x[1]), int(x[7])) for x in (l.split() for l in open("/work/chip/sim/results/c3_%s.marks" % n)) if x[0] == "M"]; w = []
    for i, m in enumerate(M[:-1]):
        if m[0] == 13:
            e = next((x for x in M[i + 1:] if x[0] == 13), None)
            if e: w.append(e[1] - M[i + 1][1])
    steps = [l.strip() for l in open(SNAP + n + ".out") if l.startswith("S ")]; assert len(steps) == 150
    write(n, dict(what=what, blocks=blocks, gp=h[1], a0=h[2], pc=h[3], brk=h[4], hwRun=sym["hwRun"], marks=marks, steps=steps, sums=[int(x) for x in open("/tmp/pk_" + n + ".sums")], cpu=[sum(w) / len(w) / 1e5, max(w) / 1e5]), blobs); print(len(marks), "marks", [m[1] for m in marks], "simulated CPU time", sum(w) / len(w) / 1e5, max(w) / 1e5)
else:
    sets = {}; blobs = []; pos = 0
    for n in ("f10", "sol", "map", "f30"):
        run("frames", "/work/eslite/results/render_" + n, "/tmp/pk_" + n); d = open("/tmp/pk_" + n + ".blk", "rb").read(); p = 0; blocks = []
        while p < len(d): a, k = struct.unpack_from("<2I", d, p); blocks.append(dict(at=a, pos=pos, len=k)); blobs.append(d[p + 8:p + 8 + k]); pos += k; p += 8 + k
        sets[n] = dict(blocks=blocks, frames=[dict(zip(("n", "list", "sum"), map(int, l.split()))) for l in open("/tmp/pk_" + n + ".lst")])
    write("frames", dict(sets=sets), blobs)
