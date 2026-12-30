#!/usr/bin/env python3
"""Compare simulated game runs with QEMU's reference and turn their marks into frame rates.

Usage: report.py [-q] <tag> ...      reads sim/results/<tag>_*.marks and sim/snap/; -q: one line per scenario

The logic runs at 60 steps per second, drawing gets the rest: fps = (1 - 60 x step) / draw, at
most 30. This is worked out for every quarter second (15 steps) and then averaged, so that
quiet moments cannot make up for busy ones.
  logic %   share of the time the 60 steps need: mean, and the busiest quarter second
  low 5 %   the frame rate that 95 % of the quarter seconds reach"""
import glob, os, re, sys
H = os.path.dirname(os.path.abspath(__file__))
INSN, LOAD, STORE, NI, ND, CYC, NS, LATI, LATD, STALL, CALLS = range(11)
def marks(path):
    return [[float(x) if "." in x else int(x) for x in l.split()[1:]] for l in open(path) if l.startswith("M ")]
def parts(ms):
    """[(kind, end - start fields)]: 10 = moving the ships, 11 = the rest of a step, 12 = drawing"""
    out, prev = [], None
    for m in ms:
        if prev and (prev[0], m[0]) in ((10, 11), (11, 12), (12, 13)):
            out.append((prev[0], [b - a for a, b in zip(prev[1:], m[1:])]))
        prev = m
    return out
quiet = "-q" in sys.argv
SNAP = os.path.join(H, os.environ.get("SNAP", "snap"))
RES = os.path.join(H, os.environ.get("RES", "results"))  # chip/sim/run.sh writes its own folder
print(f"{'run':14}{'scenario':9}{'steps':>6}{'step Mclk':>10}{'draw':>7}{'CPI':>6}{'I refill':>9}{'D':>6}{'logic %':>9}{'max':>5}{'fps':>7}{'low 5 %':>9}{'under 25':>10}")
for tag in [a for a in sys.argv[1:] if a != "-q"]:
    groups, bad = {}, []
    for f in sorted(glob.glob(f"{RES}/{tag}_*.marks")):
        p = os.path.basename(f)[len(tag) + 1:-6]
        ref = marks(f"{SNAP}/{p}.marks")
        ref = parts(ref[next(i for i, m in enumerate(ref) if m[0] == 4):])
        sim = parts(marks(f))
        # The CPU's retire signal leaves out the ecall instruction itself; QEMU counts it.
        wrong = sum(a[0] != b[0] or a[1][INSN] + a[1][CALLS] != b[1][0] for a, b in zip(sim, ref))
        state = lambda q: [l for l in open(q, errors="replace") if l.startswith("S ")]
        so, ro = state(f[:-6] + ".out"), state(f"{SNAP}/{p}.out")
        if wrong or so != ro[:len(so)] or not so: bad.append(p)
        if not quiet: print(f"  {p}: {len(sim)} parts, {wrong} with another instruction count than QEMU; {len(so)} state lines, {'equal' if so == ro[:len(so)] else 'DIFFERENT'}")
        g = groups.setdefault(re.sub(r"[a-d]$", "", p), {"step": [], "draw": [], "win": []})
        step, steps, draws = None, [], []
        for kind, v in sim:
            if kind == 10: step = v
            elif kind == 11 and step: steps.append([a + b for a, b in zip(step, v)]); draws.append([]); step = None
            elif kind == 12 and draws: draws[-1].append(v)
        for i in range(0, len(steps) - 14, 15):
            d = [v[NS] for w in draws[i:i + 15] for v in w]
            s = sum(v[NS] for v in steps[i:i + 15]) / 15
            g["win"].append((60 * s / 1e9, min(30, max(0, (1e9 - 60 * s) / (sum(d) / len(d))))))
        g["step"] += steps; g["draw"] += [v for w in draws for v in w]
    for name, g in groups.items():
        st, dr, w = g["step"], g["draw"], g["win"]
        mean = lambda L, i: sum(v[i] for v in L) / len(L)
        both = [sum(v[i] for v in st + dr) for i in range(11)]
        fps = sorted(x[1] for x in w)
        print(f"{tag:14}{name:9}{len(st):6}{mean(st, CYC) / 1e6:10.3f}{mean(dr, CYC) / 1e6:7.3f}{both[CYC] / both[INSN]:6.2f}{both[LATI] / both[NI]:9.1f}{both[LATD] / both[ND]:6.1f}"
              f"{100 * sum(x[0] for x in w) / len(w):9.0f}{100 * max(x[0] for x in w):5.0f}{sum(fps) / len(fps):7.1f}{fps[int(len(fps) * .05)]:9.1f}{sum(x < 25 for x in fps):6} /{len(fps):3}")
    if bad: print(f"  {tag}: NOT EQUAL to QEMU: {bad}")
