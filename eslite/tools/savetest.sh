#!/bin/bash
# Work container: saved games on the card, played in the emulator: savetest.sh VARIANT [core number]   (scripts saves1.txt, saves2.txt)
# 1. play with an empty SAVES.DAT, power off, take that file to a second card and go on; 2. the power goes off in the middle of a save, at several blocks:
# afterwards the game starts with the save before it; 3. bad cards; 4. a card without the file. Nothing else on the cards may change.
V=$1; C=${2:-26123001}; W=/work/eslite; X=/b/saves-$V; E=${EMU:-/b/emu5}; S="python3 $W/tools/cardsaves.py"; mkdir -p $X; rm -rf $X/*; cd $W; bad=0
for n in 1 2; do bash tools/mkgame.sh $V saves$n-$V --script $W/game/scripts/saves$n.txt > $X/card$n.txt 2>&1 & done; wait
printf 'log END of the script\n+300 end\n' > $X/end.txt
play() { local n=$1 k=$2; shift 2; nice $E $X/$n.img /b/card/saves$k-$V/ESLITE.BIN --core $C --seconds ${T:-150} --timed 1.09 --events $X/end.txt --shots $X/$n --log $X/$n.log "$@" > $X/$n.emu 2>&1; echo $? > $X/$n.exit; }
card() { cp --sparse=always /b/card/saves$2-$V.img $X/$1.img; }
part2() { card $1b 2; $S get $X/$1.img $X/$1.dat; $S put $X/$1b.img $X/$1.dat; cp --sparse=always $X/$1b.img $X/$1b.was; play $1b 2 --keep 1 "${@:2}"; $S same $X/$1b.img $X/$1b.was > $X/$1b.same || echo WRONG >> $X/$1b.same; $S get $X/$1b.img $X/$1b.dat; rm -f $X/$1b.was $X/$1b.img; }
round() { card $1 1; play $1 1 --keep 1 "${@:2}"; $S same $X/$1.img /b/card/saves1-$V.img > $X/$1.same || echo WRONG >> $X/$1.same; }
say() { echo "$1: exit $(cat $X/$1.exit) | $(grep -hE "^SAVED|^NOT SAVED|^SAVES|POWER GOES" $X/$1.log $X/$1.emu | tail -n ${2:-3} | tr '\n' ';' | cut -c1-330) | failures: $(grep -c "SCRIPT FAILED" $X/$1.log), $(cat $X/$1.same)"; }
(round good; part2 good) & (for a in 20 140; do round cut$a --cutwrite $a; part2 cut$a & done; wait) & (for a in 260 330; do round cut$a --cutwrite $a; part2 cut$a & done; wait) &
round refuse --refuse 60 & round garble --garble 90 & round forget --forget 100 & round stuck --stuck 200 &
(card none 1; python3 - $X/none.img <<'PY'
import sys; f = open(sys.argv[1], "r+b"); d = f.read(64 << 20); i = d.index(b"SAVES   DAT"); f.seek(i); f.write(b"OLDCARD DAT")
PY
$S same $X/none.img $X/none.img > /dev/null 2>&1; cp --sparse=always $X/none.img $X/none.was; play none 1 --keep 1; cmp $X/none.img $X/none.was && echo "the card was not changed" > $X/none.same || echo WRONG > $X/none.same) &
wait; for n in good goodb cut20 cut20b cut140 cut140b cut260 cut260b cut330 cut330b refuse garble forget stuck none; do [ -f $X/$n.exit ] && say $n; done
python3 tools/mksaves.py --show $X/goodb.dat; grep -l WRONG $X/*.same && bad=1; for f in $X/*.exit; do w=0; case $f in */cut*[0-9].exit) w=7;; esac; [ "$(cat $f)" = $w ] || { echo "WRONG exit $(cat $f): $f"; bad=1; }; done; rm -f $X/*.img $X/*.was; exit $bad
