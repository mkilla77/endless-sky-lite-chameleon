#!/bin/bash
# Work container: how fast a fight is with a known number of ships, all warships and all fighting (the player's included): battle10.txt with other fleets, four different fights for each number, with the chip's timing.   fighttest.sh VARIANT ["24 18 12"]
# One line per number: pictures per second in the first 10 seconds. Logs /b/fight. EMU: the emulator, J: how many at the same time.
V=$1; mkdir -p /b/fight; cd /work/eslite; rm -f /b/fight/*
one() { L=$1; k=$2; V=$3; n=fig$L-$k; P=$(((L - 1) * 4 / 9)); sed "s/^wait 300\$/wait $((300 + 37 * k))/; s/^clear\$/limit 1\nclear/; s/Pirates 4 ahead/Pirates $P ahead/; s/Large Republic 5 ahead/Large Militia $((L - 1 - P)) ahead/" game/scripts/battle10.txt > /b/fight/$n.txt
	bash tools/mkgame.sh $V $n --script /b/fight/$n.txt > /b/fight/m-$n 2>&1 || { echo "$n: no card"; exit; }
	${EMU:-/b/emu8} /b/card/$n.img /b/card/$n/ESLITE.BIN --seconds 52 --timed 1.09 --profile /b/fight/p-$n --log /b/fight/l-$n > /b/fight/o-$n 2>&1; rm -rf /b/card/$n /b/card/$n.img /b/snap/$n.*; }
export -f one; for k in 1 2 3 4; do for L in ${2:-24 18 12}; do echo $L $k $V; done; done | xargs -P ${J:-9} -L 1 nice bash -c 'one $0 $1 $2'
python3 - ${2:-24 18 12} <<'P'
import re, sys
for L in sys.argv[1:]:
    f=[]; ships=[]; sec=[]; late=[]
    for k in range(1,5):
        rows=[tuple(map(float,l.split())) for l in open(f"/b/fight/p-fig{L}-{k}")]; log=open(f"/b/fight/l-fig{L}-{k}").read(); st=re.findall(r"STATE step (\d+).*?; (\d+) ships, (\d+) shots",log); ships.append("/".join(s[1] for s in st)); a=36000+617*k
        r=[x for x in rows if a<=x[0]<a+10000]; f.append(len(r)/10); sec.append(min(sum(1 for x in r if t<=x[0]<t+1000) for t in range(a,a+9000,250))); late.append(sum(x[2] for x in r)/600)
    print(f"{L} ships: {sum(f)/4:.1f} pictures/s ({', '.join('%.1f'%x for x in f)}), slowest second {', '.join(map(str,sec))} | game speed {100*min(late):.0f} to {100*max(late):.0f} % | ships during the fight {'  '.join(ships)}")
P
