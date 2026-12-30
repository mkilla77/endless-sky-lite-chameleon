#!/usr/bin/env python3
"""Clocks per source function and line, inlined code included.
Usage: lines.py <program.elf> <profile>[,<profile>...] [-s steps] [-b <base profiles> -bs steps] [-f <pattern>] [-n lines]
  -s   steps in the profiles: prints thousands of clocks per step instead of percent
  -b   a second set (for example calm fighting) to subtract, per step
  -f   lists the source lines of the functions that match
"own" charges the innermost inlined function; "with inlined" every function on the inline stack.
The address lookup is slow, so it is kept in build/<program>.a2l."""
import argparse, hashlib, os, pickle, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
P = argparse.ArgumentParser(); P.add_argument("elf"); P.add_argument("prof"); P.add_argument("-s", type=int, default=0)
P.add_argument("-b"); P.add_argument("-bs", type=int, default=0); P.add_argument("-f"); P.add_argument("-n", type=int, default=40)
A = P.parse_args()
def load(names):
    d = {}
    for p in names.split(","):
        for l in open(p):
            a, n, c = l.split(); e = d.setdefault(a, [0, 0]); e[0] += int(n); e[1] += int(c)
    return d
prof = load(A.prof); base = load(A.b) if A.b else {}
H = os.path.dirname(os.path.abspath(__file__)); st = os.stat(A.elf)
cache = f"{H}/build/{os.path.basename(os.path.dirname(os.path.abspath(A.elf)))}.a2l"; key = (st.st_size, int(st.st_mtime))
where = {}
if os.path.exists(cache):
    k, w = pickle.load(open(cache, "rb"))
    if k == key: where = w
def short(f):
    f = f.replace("(anonymous namespace)::", "").replace("operator()", "operator[call]")
    return re.sub(r"\(.*", "", f)[:80]
def lookup(pcs):
    out = subprocess.run(["riscv-none-elf-addr2line", "-a", "-i", "-f", "-C", "-e", A.elf], input="\n".join(pcs), capture_output=True, text=True).stdout.split("\n")
    d, cur, i = {}, None, 0
    while i < len(out):
        l = out[i]
        if re.fullmatch(r"0x[0-9a-f]+", l): cur = d.setdefault("%08x" % int(l, 16), []); i += 1; continue
        if l and i + 1 < len(out): cur.append((short(l), re.sub(r" \(discriminator.*", "", out[i + 1].split("/")[-1])))
        i += 2
    return d
need = sorted(a for a in set(prof) | set(base) if a not in where)
if need:
    k = max(1, len(need) // 6 + 1)
    with ThreadPoolExecutor(6) as ex:
        for d in ex.map(lookup, [need[i:i + k] for i in range(0, len(need), k)]): where.update(d)
    pickle.dump((key, where), open(cache, "wb"))
tot = sum(v[1] for v in prof.values())
scale = 1 / 1000 / A.s if A.s else 100 / tot
def collect(d, f):
    own, incl, line = {}, {}, {}
    for a, (n, c) in d.items():
        st = where.get(a) or [("?", "?")]
        def add(t, k): e = t.setdefault(k, [0., 0.]); e[0] += n * f; e[1] += c * f
        add(own, st[0][0] + ("  " + st[0][1].split(":")[0] if "[call]" in st[0][0] else ""))
        for k in {s[0] + ("  " + s[1].split(":")[0] if "[call]" in s[0] else "") for s in st}: add(incl, k)
        if A.f:
            for s in st:
                if re.search(A.f, s[0]): add(line, " ".join(s)); break
    return own, incl, line
x = collect(prof, scale); y = collect(base, 1 / 1000 / A.bs if A.b else 0)
unit = "k clocks/step" if A.s else "% clocks"
print(f"total {tot * scale:.0f} {unit}" + (f", base {sum(v[1] for v in base.values()) / 1000 / A.bs:.0f}" if A.b else ""))
def show(a, b, title):
    print(f"\n{title}\n{unit:>14}{'CPI':>6}" + (f"{'base':>8}{'more':>8}" if A.b else ""))
    diff = lambda k: a.get(k, [0, 0])[1] - b.get(k, [0, 0])[1]
    for k in sorted(set(a) | set(b), key=lambda k: -diff(k))[:A.n]:
        n, c = a.get(k, [0, 0])
        print(f"{c:14.2f}{c / n if n else 0:6.2f}" + (f"{b.get(k, [0, 0])[1]:8.2f}{diff(k):8.2f}" if A.b else "") + f"  {k}")
if A.f: show(x[2], y[2], f"lines of {A.f}")
else: show(x[1], y[1], "with inlined functions"); show(x[0], y[0], "own code")
