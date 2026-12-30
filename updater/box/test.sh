#!/bin/bash
# In the container: plays one script of eslite/game/scripts in the emulator of the core, from a card image.   test.sh NAME
# Prints one line: ok|BAD, the name, and what was seen. Log and pictures: /out/test/NAME*   (the rules are those of eslite/tools/alltests.sh)
S=$1; O=/out/test; B=/b; D=$B/card/$S; L=$O/$S.txt; mkdir -p $O/$S $B/card; rm -f $O/$S/*; T=300; case $S in long) T=4500;; random*) T=400;; esac
/upd/box/mkgame.sh $D /work/eslite/game/scripts/$S.txt > $O/$S.make 2>&1 && python3 -I /work/soft/test/mkfat.py $D.img $D --mb 400 --per 8 >> $O/$S.make 2>&1 || { echo "BAD $S: $(grep -vE "bytes$|^[0-9]+ text" $O/$S.make | tail -n 3 | tr '\n' ' ')"; rm -rf $D $D.img; exit 1; }
printf 'log END of the script\n+300 end\n' > $B/end-$S.txt
/upd/bin/emu $D.img $D/ESLITE.BIN --seconds $T --timed 1.09 --shots $O/$S --log $L --events $B/end-$S.txt > $L.emu 2>&1; r=$?; rm -rf $D $D.img
bad=$(grep -hE "did not happen|FAULT|ERROR|STOPPED|could not|out of memory" $L $L.emu | head -n 3 | tr '\n' ' '); end=$(grep -cE "^END|END of the script" $L)
[ $S = quit ] && grep -qhE "starts flash slot 0" $L.emu && { end=1; r=0; } # "Quit" has to end in the C64 core; the emulator says so with exit code 4
speed=$(grep ^TIME $L | awk '{n++; s+=$3; if(!m || $3<m) m=$3} END {if(n) printf "%.1f pictures a second, slowest %d", s/n, m}'); heap=$(grep -oE 'heap up to [0-9a-f]+' $L | tail -n 1 | awk '{print $4}')
if [ $r = 0 ] && [ -z "$bad" ] && [ "$end" != 0 ]; then echo "ok $S | $speed | $heap"; else echo "BAD $S | exit $r $([ "$end" = 0 ] && echo "did not reach its end") $bad"; exit 1; fi
