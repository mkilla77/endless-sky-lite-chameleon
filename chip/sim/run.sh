#!/bin/bash
# The joint simulation of whole scenes (work container). Firmware: firmware.sh, bench: build.sh.
#   run.sh snap "<parts>"                      snapshots of the hardware firmware, and the reference's command lists (QEMU)
#   run.sh run <bench> <tag> "<parts>" [bench options]     -> results/<tag>_<part>.{log,marks,out}
# Parts are those of sim/scenarios.sh. JOBS=n parts at the same time.
set -u; cd "$(dirname "$0")"; D=$PWD; export JOBS=${JOBS:-4}; mkdir -p snap results
limit() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done; }
PARTS=$(sed -n '/^PARTS="/,/"$/p' ../../sim/scenarios.sh | sed -e 's/^PARTS="//' -e 's/"$//' -e 's/\$F10/--scenario fight --ships 10 --record/' -e 's/\$SOL/--system Sol --ship-cap 24 --record/')
case $1 in
snap)
	[ "${REF:-}" = only ] || FW=rv32fc-float-hw8 SNAP=$D/snap EXTRA=--half-art bash ../../sim/scenarios.sh snap "$2"
	riscv-none-elf-nm /work/eslite/build/rv32fc-float-hw8/eslite.elf > snap/symbols.txt
	while read -r p steps warm args; do
		[[ " $2 " == *" $p "* ]] || continue
		limit; mkdir -p "/tmp/ref/$p"
		../../sim/build/qemu-riscv32-vex /work/eslite/build/rv32fc-float-ref8/eslite.elf -r /tmp/es --index /work/eslite/build/eslite-index.txt \
			$args --half-art --render-commands "/tmp/ref/$p" --steps $steps --warmup $warm > "snap/$p.ref.out" 2> "snap/$p.ref.err" || echo "$p reference: exit $?" &
	done <<< "$PARTS"
	wait; for p in $2; do echo "$p: $(ls /tmp/ref/$p | grep -c cmd) reference pictures"; done ;;
run)
	N=$2; TAG=$3; WANT=$4; shift 4
	while read -r p steps warm args; do
		[[ " $WANT " == *" $p "* ]] || continue
		limit; build/$N snap/$p.snap syms=snap/symbols.txt ref=/tmp/ref/$p first=$(((warm + 1) / 2)) marks=results/${TAG}_$p.marks out=results/${TAG}_$p.out "$@" > results/${TAG}_$p.log 2>&1 || echo "$p: exit $?" &
	done <<< "$PARTS"
	wait ;;
esac
