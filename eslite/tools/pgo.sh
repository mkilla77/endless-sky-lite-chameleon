#!/bin/bash
# Profile-guided build (Stage 1b): instrumented build, training runs, final build.
# The training runs use other scenarios and seeds than the gate runs (tools/sweep1b.sh):
# a 20-ship fight (seed 7), a 6-ship fight (seed 3), flight in Alioth and Vega, the map;
# all with --record (the core always builds blitter command lists).
# With FLOAT=1 it first regenerates gen/float (tools/floatport.py).
# XOPT="-DES_HW" builds the version for the core's own blitter; XRUN: more options for the training runs.
# J=<jobs> sets how many compilers run at once (16).
# Usage: tools/pgo.sh <tag> <variant> <float 0|1>   e.g. tools/pgo.sh -float-pgo rv32fc 1
cd /work/eslite
TAG=$1; V=$2; FLOAT=$3; STAGE=${4:-all}   # all, "use" to rebuild from existing profiles, "train" to stop after the training
B=$V$TAG
[ "$FLOAT" = 1 ] && python3 -I tools/floatport.py
if [ "$STAGE" != use ]; then
rm -rf build/$B build/pgo-data/$B
# Bare-metal libgcov cannot create directories: make the profile folder first.
mkdir -p build/pgo-data/$B
make VARIANT=$V FLOAT=$FLOAT OPT="-O2 -flto=auto $XOPT" TAG=$TAG PGO=gen -j${J:-16} 2>&1 | grep -E "error|built" | head
[ -f build/$B/eslite.elf ] || { echo "gen build failed"; exit 1; }
if [ ! -d /tmp/es ]; then
	mkdir -p /tmp/es
	(cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -)
fi
t() { tools/run.sh "$@" $XRUN > /dev/null; }   # one after the other: they add to the same profile
t pgo_t1 $B 0 -- --scenario fight --ships 20 --steps 600 --warmup 30 --seed 7 --record
t pgo_t2 $B 0 -- --scenario fight --ships 6 --steps 600 --warmup 30 --seed 3 --record
t pgo_t3 $B 0 -- --system Alioth --steps 900 --warmup 300 --seed 5 --record
t pgo_t4 $B 0 -- --system Vega --steps 600 --warmup 200 --seed 9 --record
t pgo_t5 $B 0 -- --scenario map --steps 60 --warmup 5 --record
find build/pgo-data/$B -name '*.gcda' | wc -l
fi
rm -rf build/$B
[ "$STAGE" = train ] && exit
make VARIANT=$V FLOAT=$FLOAT OPT="-O2 -flto=auto $XOPT" TAG=$TAG PGO=use -j${J:-16} 2>&1 | grep -E "error|built" | head
