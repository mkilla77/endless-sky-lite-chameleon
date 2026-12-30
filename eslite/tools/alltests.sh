#!/bin/bash
# Work container: every script of game/scripts played by a finished core build in the emulator with the chip's timing, several at a time.
#   alltests.sh VARIANT [scripts...]      default: all but train, quit and the saves; J=4 at a time. Log: /b/all-<variant>/<script>.txt, one line per script here. Exit 1 if one failed.
V=$1; shift; W=/work/eslite; export AS=${AS:--all}; X=/b/all-$V$AS; mkdir -p $X; rm -f $X/*; cd $W
[ $# -gt 0 ] || set -- long round random1 random2 random3 battle battle10 first death pilots menu map shop info lists
[ -x /b/emu5 ] || (cd /work/board/emu && g++ -O2 -std=c++20 emu.cpp -o /b/emu5)
one() {
	local s=$1 t=300; [ $s = long ] && t=4500; [[ $s = random* ]] && t=400
	EMU=${EMU:-/b/emu5} AS=${AS:--all} TAIL=200 LAST=3 bash tools/coretest.sh $V $s $t --timed 1.09 > $X/$s.txt 2>&1; local r=$?
	local bad=$(grep -cE "did not happen|FAULT|ERROR|STOPPED|could not|out of memory" $X/$s.txt); local T=$(grep TIME results/play/core-$s$AS.txt | tail -1)
	echo "$([ $r = 0 ] && [ $bad = 0 ] && grep -q "END" $X/$s.txt && echo ok || echo BAD) $s: exit $r, $bad failures | $(grep -c ^TIME results/play/core-$s$AS.txt) x 10 s, $(grep ^TIME results/play/core-$s$AS.txt | awk '{n++; s+=$3; if(!m || $3<m) m=$3} END {if(n) printf "mean %.1f pictures/s, slowest 10 s: %d", s/n, m}') | $(echo $T | grep -oE '[0-9]+ steps lost, [0-9]+ pauses of [0-9]+ ms, heap up to [0-9a-f]+')" | tee $X/$s.sum
}
export -f one; export V W X
printf '%s\n' "$@" | xargs -P ${J:-4} -I{} bash -c 'one {}'
! grep -L "^ok" $X/*.sum | grep -q .
