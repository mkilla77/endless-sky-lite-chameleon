"""Summarise ES-lite benchmark runs: per-step and per-frame instruction counts,
memory accesses and cache misses from the insnmark output (<name>.marks),
next to what the benchmark printed (<name>.txt).

Usage: python -I analyze.py <results-dir> <name>...
Prints one block per run, plus a cycle estimate for a VexRiscv-like core:
  cycles = CPI * instructions + miss penalty * (I-cache misses + D-cache load misses)
           + store cost * stores
with an optimistic and a pessimistic set of parameters (see below).
"""
import os
import statistics
import sys

# (CPI without memory stalls, cycles per cache-line refill, extra cycles per store)
MODELS = {"optimistic": (1.2, 25, 0.5), "pessimistic": (1.6, 45, 2.0)}
FIELDS = ("insns", "loads", "stores", "imiss", "dmiss")


def read_marks(path):
    marks = []
    with open(path) as f:
        for line in f:
            parts = line.split()
            if parts and parts[0] == "M":
                marks.append((int(parts[1]), [int(x) for x in parts[2:7]]))
    return marks


def diff(a, b):
    return [y - x for x, y in zip(a, b)]


def cycles(v, model):
    cpi, miss, store = MODELS[model]
    insns, loads, stores, imiss, dmiss = v
    return cpi * insns + miss * (imiss + dmiss) + store * stores


def pct(values, p):
    s = sorted(values)
    return s[min(len(s) - 1, int(round(p / 100 * (len(s) - 1))))]


def summary(label, vectors):
    if not vectors:
        return
    ins = [v[0] for v in vectors]
    opt = [cycles(v, "optimistic") for v in vectors]
    pes = [cycles(v, "pessimistic") for v in vectors]
    tot = [sum(v[i] for v in vectors) for i in range(5)]
    print(f"  {label:<14} n={len(vectors):4d}  insns mean {statistics.mean(ins) / 1e3:8.0f}k  p50 "
          f"{pct(ins, 50) / 1e3:8.0f}k  p95 {pct(ins, 95) / 1e3:8.0f}k  max {max(ins) / 1e3:8.0f}k"
          f"  | loads {tot[1] / tot[0]:.2f}/insn stores {tot[2] / tot[0]:.2f}/insn"
          f"  I$ miss {1e3 * tot[3] / tot[0]:.1f}/kinsn  D$ miss {100 * tot[4] / max(1, tot[1]):.1f}% of loads"
          f"  | Mcycles mean {statistics.mean(opt) / 1e6:.2f}-{statistics.mean(pes) / 1e6:.2f}"
          f"  p95 {pct(opt, 95) / 1e6:.2f}-{pct(pes, 95) / 1e6:.2f}  max {max(opt) / 1e6:.2f}-{max(pes) / 1e6:.2f}")


def analyze(results, name):
    marks = read_marks(os.path.join(results, name + ".marks"))
    info = [line.rstrip() for line in open(os.path.join(results, name + ".txt"))
            if not line.startswith("S ")]
    print(f"== {name}")
    for line in info:
        if line.startswith(("RUN", "FIGHT", "PLAYER", "GL ", "HEAP", "LOAD")):
            print("  " + line)
    pos = {m: v for m, v in reversed(marks)}
    if 1 in pos and 2 in pos:
        load = diff(pos[1], pos[2])
        ready = diff(pos[2], pos[3]) if 3 in pos else None
        print(f"  load data: {load[0] / 1e9:.2f} G insns ({cycles(load, 'optimistic') / 90e6:.0f}-"
              f"{cycles(load, 'pessimistic') / 90e6:.0f} s at 90 MHz)"
              + (f"; settings+shaders {ready[0] / 1e6:.0f} M insns" if ready else ""))
    steps, frames = [], []
    main, calc, draw = [], [], []
    current = None
    for m, v in marks:
        if m == 10:
            current = {10: v}
        elif current is not None and m in (11, 12, 13):
            current[m] = v
            if m == 13 or m == 12:
                pass
        if current is not None and m == 12:
            main.append(diff(current[10], current[11]))
            calc.append(diff(current[11], current[12]))
            steps.append(diff(current[10], current[12]))
        if current is not None and m == 13:
            draw.append(diff(current[12], current[13]))
    # A 30 fps frame: two logic steps and one draw.
    for i in range(min(len(steps) // 2, len(draw))):
        s1, s2, d = steps[2 * i], steps[2 * i + 1], draw[i]
        frames.append([a + b + c for a, b, c in zip(s1, s2, d)])
    summary("step main", main)
    summary("step calc", calc)
    summary("step (both)", steps)
    summary("draw", draw)
    summary("frame 2s+1d", frames)
    if frames:
        for model in MODELS:
            c = [cycles(v, model) for v in frames]
            print(f"  30 fps needs {model}: mean {statistics.mean(c) * 30 / 1e6:.0f} MHz,"
                  f" p95 {pct(c, 95) * 30 / 1e6:.0f} MHz, max {max(c) * 30 / 1e6:.0f} MHz")
    print()


def main():
    results = sys.argv[1]
    print("cycle models (CPI, refill cycles, extra cycles per store):", MODELS)
    for name in sys.argv[2:]:
        analyze(results, name)


if __name__ == "__main__":
    main()
