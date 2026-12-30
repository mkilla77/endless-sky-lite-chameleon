#!/usr/bin/env python3
"""Play the measured step and draw times against the clock, as the game loop would run them.

Usage: play.py <tag> ...
A logic step is due every 1/60 s and runs as soon as it can. A picture is drawn at most every
1/30 s, when no step is due, or at the latest after 4 steps (so there are always 15 fps).
If the logic falls behind, it catches up as soon as there is time.
  late   how far the game's clock was behind real time, at the worst moment; one drawing alone
         delays a step by about 5 ms. Over 50 ms would be visible as a slowdown."""
import glob, os, re, sys
sys.argv, args = [sys.argv[0]], sys.argv[1:]
H = os.path.dirname(os.path.abspath(__file__))
source = open(f"{H}/report.py").read()
exec(source[source.index("INSN,"):source.index("quiet =")])
def play(steps, draws):
    t, k, since, nextDraw, frames, late = 0., 0, 0, 0., [], []
    while k < len(steps):
        due = k * 1e9 / 60
        if t >= nextDraw and since and (t < due or since >= 4):
            t += draws[k - 1]; frames.append(t); since = 0
            nextDraw = max(nextDraw + 1e9 / 30, t - 1e9 / 30)
        elif t >= due:
            late.append((t - due) / 1e6); t += steps[k]; k += 1; since += 1
        else: t = min(due, nextDraw) if since and nextDraw > t else due
    return t, frames, late
print(f"{'run':8}{'scenario':9}{'seconds':>8}{'fps':>6}{'worst half second':>19}{'late ms: mean':>15}{'max':>6}{'steps over 50 ms late':>23}")
for tag in args:
    groups = {}
    for f in sorted(glob.glob(f"{H}/results/{tag}_*.marks")):
        name = re.sub(r"[a-d]$", "", os.path.basename(f)[len(tag) + 1:-6])
        steps, draws, last = [], [], None
        for kind, v in parts(marks(f)):
            if kind == 10: last = v[NS]
            elif kind == 11 and last is not None: steps.append(last + v[NS]); draws.append(None); last = None
            elif kind == 12 and draws: draws[-1] = v[NS]
        known = [d for d in draws if d]
        for i in range(len(draws)):
            if not draws[i]: draws[i] = next((d for d in reversed(draws[:i]) if d), known[0])
        # The fight's parts follow each other without a gap; the others are separate moments.
        runs = groups.setdefault(name, [])
        if name == "f10" and runs: runs[0][0].extend(steps); runs[0][1].extend(draws)
        else: runs.append((steps, draws))
    for name, runs in groups.items():
        T = F = 0; late = []; worst = 99
        for steps, draws in runs:
            t, frames, l = play(steps, draws); T += t; F += len(frames); late += l
            for i in range(int(t / 1e8) - 4): worst = min(worst, 2 * sum(i * 1e8 <= x < i * 1e8 + 5e8 for x in frames))
        print(f"{tag:8}{name:9}{T / 1e9:8.1f}{F * 1e9 / T:6.1f}{worst:15} fps{sum(late) / len(late):15.1f}{max(late):6.0f}{sum(x > 50 for x in late):16} of {len(late)}")
