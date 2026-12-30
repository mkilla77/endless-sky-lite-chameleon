#!/usr/bin/env python3
"""Clocks per function including everything it calls (tb tree=FILE).
Usage: tree.py <program.elf> <tree file> <steps> [-n lines] [-c <pattern>: callers and callees of the matches]"""
import argparse, bisect, re, subprocess
P = argparse.ArgumentParser(); P.add_argument("elf"); P.add_argument("tree"); P.add_argument("steps", type=float)
P.add_argument("-n", type=int, default=60); P.add_argument("-c"); A = P.parse_args()
names = {}
for l in subprocess.run(["riscv-none-elf-nm", "-C", "--defined-only", A.elf], capture_output=True, text=True).stdout.splitlines():
    a, t, n = l.split(" ", 2)
    if t in "tTwW": names.setdefault(int(a, 16), re.sub(r"std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> >", "string", n))
nm = lambda a: names.get(a, hex(a))[:120]
F, E = {}, []
for l in open(A.tree):
    f = l.split()
    if f[0] == "F": F[int(f[1], 16)] = (int(f[2]), int(f[3]))
    else: E.append((int(f[1], 16), int(f[2], 16), int(f[3]), int(f[4])))
inner = {}
for a, b, n, c in E: inner[a] = inner.get(a, 0) + c
if not A.c:
    print("k clocks/step    own   calls/step")
    for a, (n, c) in sorted(F.items(), key=lambda x: -x[1][1])[:A.n]:
        print(f"{c / A.steps / 1000:10.1f} {max(0, c - inner.get(a, 0)) / A.steps / 1000:8.1f} {n / A.steps:10.1f}  {nm(a)}")
else:
    for a, (n, c) in sorted(F.items(), key=lambda x: -x[1][1]):
        if not re.search(A.c, nm(a)): continue
        print(f"\n{nm(a)}: {c / A.steps / 1000:.1f} k clocks/step, {n / A.steps:.1f} calls")
        for x in sorted((e for e in E if e[1] == a), key=lambda e: -e[3])[:8]: print(f"   from {x[3] / A.steps / 1000:8.1f} {x[2] / A.steps:8.1f}  {nm(x[0])}")
        for x in sorted((e for e in E if e[0] == a), key=lambda e: -e[3])[:A.n]: print(f"     to {x[3] / A.steps / 1000:8.1f} {x[2] / A.steps:8.1f}  {nm(x[1])}")
