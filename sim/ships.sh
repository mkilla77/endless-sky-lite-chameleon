#!/bin/bash
# How many ships can a fight have? Opening volley (steps 90-119) and later (steps 300-329) with N ships.
# Usage: ships.sh <cpu> "<ship counts>" [bench options]     needs /tmp/es (scenarios.sh snap makes it)
cd /work/sim; FW=${FW:-rv32fc-float-opt7}; T=/tmp/ships; mkdir -p $T; CPU=$1; N=$2; shift 2; JOBS=${JOBS:-4}
limit() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done; }
for n in $N; do for w in 90 300; do limit
	( build/qemu-riscv32-vex -plugin /work/eslite/tools/insnmark/insnmark.so,out=$T/$n.$w.ref,cache=0 -d plugin /work/eslite/build/$FW/eslite.elf -r /tmp/es \
		--index /work/eslite/build/eslite-index.txt --scenario fight --ships $n --record --steps 30 --warmup $w --snapshot $T/$n.$w.snap > $T/$n.$w.out 2>/dev/null
	build/tb_$CPU $T/$n.$w.snap blit=f30 marks=$T/$n.$w.marks out=$T/$n.$w.sim "$@" > $T/$n.$w.log 2>&1 ) &
done; done; wait
python3 -I - $T $N <<'PY'
import sys
T = sys.argv[1]
def marks(p): return [[float(x) if "." in x else int(x) for x in l.split()[1:]] for l in open(p) if l.startswith("M ")]
print("ships   moment      ms per step (16.7 available)   ms per drawing   fps    ships / projectiles")
for n in sys.argv[2:]:
    for w in (90, 300):
        prev = None; step = draw = 0; ns = nd = 0; worst = 0; cur = 0
        for m in marks(f"{T}/{n}.{w}.marks"):
            if prev:
                d = (m[7] - prev[7]) / 1e6; k = (prev[0], m[0])
                if k == (10, 11): cur = d; ns += 1; step += d
                if k == (11, 12): step += d; worst = max(worst, cur + d)
                if k == (12, 13): draw += d; nd += 1
            prev = m
        s, dr = step / ns, draw / max(1, nd); S = [l.split() for l in open(f"{T}/{n}.{w}.sim", errors="replace") if l.startswith("S ")]
        fps = max(0, min(30, (1000 - 60 * s) / dr))
        print(f"{n:>5}   {'volley' if w == 90 else 'later ':8} {s:6.1f} mean {worst:6.1f} max {'':8} {dr:6.1f} {'':10} {fps:5.1f}   {S[-1][2]} / {S[-1][3]}")
PY
