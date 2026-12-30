#!/bin/bash
# Work container: what the setting "Most ships in a system" does: Alioth's own traffic (game/scripts/alioth.txt), three minutes, four times for each limit, with the chip's timing.   limittest.sh VARIANT [limits, default "24 18 12"]   S=<another system>   A=0|1|2: the setting "Asteroid fields" (2: all)
# One line per limit: ships in the system, pictures per second, steps lost. Logs /b/limit<A>. EMU: the emulator, J: how many at the same time.
V=$1; export S=${S:-Alioth} A=${A:-2}; export D=/b/limit$A; mkdir -p $D; cd /work/eslite; rm -f $D/*
one() { L=$1; k=$2; V=$3; n=lim$L-$k-$A; sed "s/^limit 24\$/limit $L\nasteroids $A/; s/^enter Alioth\$/enter $S/; s/^until flying 600\$/&\nwait $((37 * k))/" game/scripts/alioth.txt > $D/$n.txt; bash tools/mkgame.sh $V $n --script $D/$n.txt > $D/m-$n 2>&1 || { echo "$n: no card"; exit; }
	printf 'log END of the script\n+300 end\n' > $D/e-$n; ${EMU:-/b/emu8} /b/card/$n.img /b/card/$n/ESLITE.BIN --seconds 280 --timed 1.09 --events $D/e-$n --log $D/l-$n > $D/o-$n 2>&1; rm -rf /b/card/$n /b/card/$n.img /b/snap/$n.*; }
export -f one; for k in 1 2 3 4; do for L in ${2:-24 18 12}; do echo $L $k $V; done; done | xargs -P ${J:-9} -L 1 nice bash -c 'one $0 $1 $2'
python3 - ${2:-24 18 12} <<'P'
import os, re, sys
for L in sys.argv[1:]:
    ships=[]; p=[]; lost=0; low=[]; bad=[]; step=[]
    for k in range(1,5):
        t=open(f"{os.environ['D']}/l-lim{L}-{k}-{os.environ['A']}").read(); S=os.environ["S"]; a=max(t.find("system " + S), 0); ships+=[int(x) for x in re.findall("system " + S + r".*?; (\d+) ships", t)]; step+=[int(x) for x in re.findall(r"step (\d+) us", t[a:])]
        r=re.findall(r"TIME \d+: (\d+) pictures/s, slowest second (\d+).*?(\d+) steps lost",t[a:])[1:]; p+=[int(x[0]) for x in r]; low+=[int(x[1]) for x in r]; lost+=int(r[-1][2]) if r else 0
        if "SCRIPT FAILED" in t or "FAULT" in t or not r: bad.append(k)
    print(f"limit {L}: ships {sum(ships)/len(ships):.1f} on average, {max(ships)} at most | {sum(p)/len(p):.1f} pictures/s, slowest 10 s {min(p)}, slowest second {min(low)}, {sum(x<25 for x in p)} of {len(p)} pieces below 25 | step {sum(step)/len(step)/1000:.1f} ms, at most {max(step)/1000:.1f} | {lost} steps lost{' | WRONG: '+str(bad) if bad else ''}")
P
