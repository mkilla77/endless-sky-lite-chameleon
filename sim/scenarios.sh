#!/bin/bash
# The game on the simulated CPU, in parts that start from their own snapshots.
#   scenarios.sh snap                      make the snapshots and QEMU's reference output (sim/snap)
#   scenarios.sh run <cpu> <tag> <parts> [bench options]     parts: "all" or a list like "f10a sola"
# The four "vol" parts (not in "all") are the opening volley of fight 10: steps 30-89.
# FW=<build> and SNAP=<folder> choose another firmware and its own snapshots. EXTRA=<options> adds options for the game (snap only).
# Results: sim/results/<tag>_<part>.{log,marks,out}. Compare and sum up with report.py.
cd /work/sim; SNAP=${SNAP:-snap}; FW=${FW:-rv32fc-float-sim}; mkdir -p $SNAP results
F10="--scenario fight --ships 10 --record"
SOL="--system Sol --ship-cap 24 --record"
# part, steps, warm-up (the point in the game where the part starts), options
# The longest part comes first, so that the others fill the remaining cores.
PARTS="f30a 50 200 --scenario fight --ships 30 --record
f10a 150 60 $F10
f10b 150 210 $F10
f10c 150 360 $F10
f10d 150 510 $F10
sola 150 600 $SOL
solb 150 1050 $SOL
solc 150 1500 $SOL
sold 150 1950 $SOL
idle 150 60 --record
vola 15 90 $F10
volb 15 105 $F10
volc 15 120 $F10
vold 15 135 $F10"
JOBS=${JOBS:-8}
limit() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done; }
case $1 in
snap)
	mkdir -p /tmp/es; (cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -)
	while read -r p steps warm args; do
		[ -z "$2" ] || [[ " $2 " == *" $p "* ]] || continue
		limit
		build/qemu-riscv32-vex -plugin /work/eslite/tools/insnmark/insnmark.so,out=$SNAP/$p.marks,cache=1,icache=16384,iways=2,dcache=16384,dways=2 -d plugin \
			/work/eslite/build/$FW/eslite.elf -r /tmp/es --index /work/eslite/build/eslite-index.txt \
			$args ${EXTRA:-} --steps $steps --warmup $warm --snapshot $SNAP/$p.snap > $SNAP/$p.out 2> $SNAP/$p.err || echo "$p: exit $?" &
	done <<< "$PARTS"
	wait; ls -l $SNAP/*.snap | awk '{print $5, $9}' ;;
run)
	N=$2; TAG=$3; WANT=$4; shift 4
	while read -r p steps warm args; do
		{ [ "$WANT" = all ] && [[ $p != vol* ]]; } || [[ " $WANT " == *" $p "* ]] || continue
		limit
		case $p in f10*|vol*) b=f10 ;; sol*) b=sol ;; f30*) b=f30 ;; *) b=sol ;; esac
		build/tb_$N $SNAP/$p.snap blit=$b marks=results/${TAG}_$p.marks out=results/${TAG}_$p.out "$@" > results/${TAG}_$p.log 2>&1 || echo "$p: exit $?" &
	done <<< "$PARTS"
	wait ;;
esac
