#!/bin/bash
# Work container: eight different 10-ship battles with the chip's timing: battle10.txt with other waiting times before the fleets appear, so chance picks other ships.   tenbattles.sh VARIANT
# One line per battle: ships and shots, pictures per second, processor time per picture. Logs /b/ten, cards /b/card/ten1..8 (delete them afterwards)
V=$1; mkdir -p /b/ten; cd /work/eslite; rm -f /b/ten/*
one() { k=$1; V=$2; sed "s/^wait 300\$/wait $((300 + 37 * k))/" game/scripts/battle10.txt > /b/ten/t$k.txt; bash tools/mkgame.sh $V ten$k --script /b/ten/t$k.txt > /b/ten/m$k.txt 2>&1 || { echo "ten$k: no card"; exit; }
	${EMU:-/b/emu5} /b/card/ten$k.img /b/card/ten$k/ESLITE.BIN --seconds 52 --timed 1.09 --profile /b/ten/p$k --log /b/ten/l$k > /b/ten/e$k 2>&1; }
export -f one; seq 1 8 | xargs -P 6 -I{} nice bash -c "one {} $V"
python3 - <<'P'
import re
for k in range(1,9):
    rows=[tuple(map(float,l.split())) for l in open(f"/b/ten/p{k}")]; log=open(f"/b/ten/l{k}").read(); st=re.findall(r"STATE step (\d+).*?; (\d+) ships, (\d+) shots",log); lost=re.findall(r"(\d+) steps lost",log)
    a=36000+617*k; r=[x for x in rows if a<=x[0]<a+11000]; best=max(((sum(x[1] for x in r[i:i+30])/30/100,r[i][0]) for i in range(len(r)-30)),default=(0,0))
    gaps=[(b[0]-c[0],c[0]) for c,b in zip(r,r[1:])]; slow=sum(g>34.5 for g,_ in gaps); sec=min(sum(1 for x in r if t<=x[0]<t+1000) for t in range(int(a),int(a+10000),250))
    print(f"battle {k}: ships/shots {' '.join(s[1]+'/'+s[2] for s in st)} | {len(r)/11:.1f} pictures/s, slowest second {sec}, {slow} pictures late, steps per picture {sum(x[2] for x in r)/len(r):.2f} | processor mean {sum(x[1] for x in r)/len(r)/100:.1f} ms, busiest second {best[0]:.1f} ms at {best[1]/1000:.1f} s, longest {max(x[1] for x in r)/100:.1f} ms | lost {lost[-1] if lost else '?'}")
P
