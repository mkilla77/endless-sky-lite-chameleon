#!/bin/bash
# Short runs (30 steps from four snapshots) for comparing memory systems and CPUs, side by side.
# Usage: variants.sh <file with lines "tag cpu options...">     then report.py -q <tags>
cd /work/sim; JOBS=${JOBS:-8}
while read -r tag cpu opts; do
	[ -z "$tag" ] && continue
	for p in ${PARTS:-f10b f10d solb sold}; do
		while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done
		case $p in f10*) b=f10 ;; *) b=sol ;; esac
		build/${TB:-tb}_$cpu ${SNAP:-snap}/$p.snap blit=$b steps=${STEPS:-30} marks=results/${tag}_$p.marks out=results/${tag}_$p.out $opts > results/${tag}_$p.log 2>&1 || echo "$tag $p: exit $?" &
	done
done < "$1"
wait
