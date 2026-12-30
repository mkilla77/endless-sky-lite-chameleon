#!/usr/bin/env python3
"""Who calls a function, from the profiles of tb (prof=FILE).
Usage: calls.py <program.elf> <prof,prof,...> <steps> <regex of the called function> [lines]
Prints calls per step by called function, then by call site with its source line."""
import collections, re, subprocess, sys
elf, profs, steps, pat = sys.argv[1], sys.argv[2], float(sys.argv[3]), re.compile(sys.argv[4])
top = int(sys.argv[5]) if len(sys.argv) > 5 else 25
n = collections.Counter()
for p in profs.split(","):
    for l in open(p):
        a, c, _ = l.split(); n[int(a, 16)] += int(c)
sites, total = collections.Counter(), collections.Counter()
P = subprocess.Popen(["riscv-none-elf-objdump", "-d", "-C", "--no-show-raw-insn", elf], stdout=subprocess.PIPE, text=True, errors="replace")
fn = ""
for l in P.stdout:
    m = re.match(r"^([0-9a-f]+) <(.*)>:$", l)
    if m: fn = m[2]; continue
    m = re.match(r"^\s*([0-9a-f]+):\s+(jal|j|call|tail|jalr)\s+(.*)$", l)
    if not m: continue
    t = re.search(r"<(.*)>$", m[3].strip())
    if not t or re.search(r"\+0x[0-9a-f]+$", t[1]) or not pat.search(t[1]): continue
    c = n.get(int(m[1], 16), 0)
    if c: sites[(m[1], fn, t[1])] += c; total[t[1]] += c
print("calls per step, by called function")
for t, c in total.most_common(12): print(f"{c/steps:9.1f}  {t[:120]}")
best = sites.most_common(top)
out = subprocess.run(["riscv-none-elf-addr2line", "-e", elf] + [a for (a, _, _), _ in best], capture_output=True, text=True).stdout.split("\n")
print("by call site")
for ((a, f, t), c), w in zip(best, out): print(f"{c/steps:9.1f}  {w.split('/')[-1][:34]:34s} {re.sub(r'[(].*', '', f)[:60]:60s} -> {re.sub(r'[(].*', '', t)[:60]}")
