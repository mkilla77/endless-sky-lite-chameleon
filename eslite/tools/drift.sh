#!/bin/bash
# Stage 1b behaviour check: the same fights in the double build and the float port.
# Usage: tools/drift.sh <double variant> <float variant> <ships> <seeds> <steps>
#   e.g. tools/drift.sh rv32d-c rv32f-float 10 20 2400
# Prints one line per seed: the OUTCOME lines of both builds.
cd /work/eslite
D=$1; F=$2; SHIPS=$3; SEEDS=$4; STEPS=$5
if [ ! -d /tmp/es ]; then
	mkdir -p /tmp/es
	(cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -)
fi
ARGS="--scenario fight --ships $SHIPS --steps $STEPS --warmup 0 --draw-every 0"
for seed in $(seq 1 $SEEDS); do
	tools/run.sh drift_d_${SHIPS}_$seed $D 0 -- $ARGS --seed $seed > /dev/null &
	tools/run.sh drift_f_${SHIPS}_$seed $F 0 -- $ARGS --seed $seed > /dev/null &
	if (( seed % 4 == 0 )); then wait; fi
done
wait
for seed in $(seq 1 $SEEDS); do
	d=$(grep OUTCOME results/drift_d_${SHIPS}_$seed.txt | sed -E 's/OUTCOME side ([0-9]): ([0-9]+) of ([0-9]+) left, health ([0-9.]+)/\2\/\3 (\4)/' | tr '\n' ' ')
	f=$(grep OUTCOME results/drift_f_${SHIPS}_$seed.txt | sed -E 's/OUTCOME side ([0-9]): ([0-9]+) of ([0-9]+) left, health ([0-9.]+)/\2\/\3 (\4)/' | tr '\n' ' ')
	echo "seed $seed  double: $d  float: $f"
done
