#!/bin/bash
# Stage 1b: the gate scenarios on an LTO build of the current code (rv32dc, 16K/2 + 16K/2 caches).
# Usage: tools/sweep1b.sh <tag> [variant] [float]   e.g. tools/sweep1b.sh -lto1b rv32dc
#        tools/sweep1b.sh -float-lto rv32fc 1   (the float port)
# Environment: PGO=use (a build from tools/pgo.sh); EXTRA="--record" adds bench options and
# SUFFIX=_rec is added to the result names.
cd /work/eslite
TAG=${1:--lto1b}; V=${2:-rv32dc}; FLOAT=${3:-0}
[ "$FLOAT" = 1 ] && python3 -I tools/floatport.py
make VARIANT=$V FLOAT=$FLOAT OPT="-O2 -flto=auto" TAG=$TAG PGO=$PGO -j16 2>&1 | grep -E "error|built" | head -20
[ -f build/$V$TAG/eslite.elf ] || { echo "build failed"; exit 1; }
B=$V$TAG
N=$B$SUFFIX
C16="icache=16384 iways=2 dcache=16384 dways=2"
F10="--scenario fight --ships 10 --steps 600 --warmup 60 $EXTRA"
SOL="--system Sol --steps 1800 --warmup 600 $EXTRA"
r() { tools/run.sh "$@"; }
# Copy the game files once, before the parallel runs (run.sh copies them if missing).
if [ ! -d /tmp/es ]; then
	mkdir -p /tmp/es
	(cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -)
fi
r g_${N}_f10 $B 1 $C16 -- $F10 &
r g_${N}_sol $B 1 $C16 -- $SOL &
r g_${N}_sol_cap24 $B 1 $C16 -- $SOL --ship-cap 24 &
r g_${N}_sol_cap20 $B 1 $C16 -- $SOL --ship-cap 20 &
wait
r g_${N}_idle $B 1 $C16 -- --steps 300 --warmup 60 $EXTRA &
r g_${N}_f30 $B 1 $C16 -- --scenario fight --ships 30 --steps 600 --warmup 60 $EXTRA &
r pm_${N}_sol $B 1 $C16 profile=/work/eslite/results/pm_${N}_sol.prof -- $SOL &
r pm_${N}_f10 $B 1 $C16 profile=/work/eslite/results/pm_${N}_f10.prof -- $F10 &
wait
riscv-none-elf-nm -n -C --defined-only build/$B/eslite.elf > results/sym_$B.txt
riscv-none-elf-size build/$B/eslite.elf
echo sweep1b done
