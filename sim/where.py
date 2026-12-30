#!/usr/bin/env python3
"""Where the clocks go: joins a per-instruction profile (tb prof=FILE) with the program.
Usage: where.py <profile> <objdump -d --no-show-raw-insn output>
The clocks between two retired instructions are charged to the later one."""
import re, sys
CLASSES = [("fp divide, root", r"f(div|sqrt)\."), ("fp add, sub, mul, fused", r"f(n?m?add|n?m?sub|mul)\."), ("fp convert, compare, move", r"f(cvt|eq|lt|le|mv|sgnj|abs|neg|min|max|class)|fcvt"),
           ("fp load", r"c?\.?flw"), ("fp store", r"c?\.?fsw"), ("load", r"l[bhw]u?$"), ("store", r"s[bhw]$"), ("divide", r"(div|rem)u?$"), ("multiply", r"mul"),
           ("branch", r"b(eq|ne|lt|ge|gt|le)"), ("call, jump, return", r"(j|jal|jr|jalr|ret|tail|call)$")]
code, func, name = {}, {}, "?"
for l in open(sys.argv[2], errors="replace"):
    m = re.match(r"\s*([0-9a-f]+):\t(\S+)", l)
    if m: code[int(m[1], 16)] = m[2]; func[int(m[1], 16)] = name; continue
    m = re.match(r"[0-9a-f]+ <(.*)>:$", l)
    if m: name = m[1]
tot = {}; fn = {}; N = C = 0
for l in open(sys.argv[1]):
    pc, n, c = l.split(); pc, n, c = int(pc, 16), int(n), int(c)
    op = code.get(pc, "?"); k = next((a for a, r in CLASSES if re.match(r, op)), "other integer")
    t = tot.setdefault(k, [0, 0]); t[0] += n; t[1] += c; N += n; C += c
    t = fn.setdefault(func.get(pc, "?"), [0, 0]); t[0] += n; t[1] += c
print(f"{N} instructions, {C} clocks, CPI {C / N:.2f}")
print(f"{'class':28}{'insns %':>8}{'clocks %':>9}{'clocks each':>12}")
for k, (n, c) in sorted(tot.items(), key=lambda x: -x[1][1]): print(f"{k:28}{100 * n / N:8.1f}{100 * c / C:9.1f}{c / n:12.2f}")
print("\nfunctions with the most clocks")
for k, (n, c) in sorted(fn.items(), key=lambda x: -x[1][1])[:int(sys.argv[3]) if len(sys.argv) > 3 else 16]: print(f"{100 * c / C:6.1f} %  CPI {c / n:5.2f}  {k[:110]}")
