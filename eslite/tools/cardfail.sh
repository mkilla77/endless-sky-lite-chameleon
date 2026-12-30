#!/bin/bash
# Work container: what the game does when the card fails: cardfail.sh VARIANT [core]     (the emulator needs --hang, --sulk, --other, --pull: board/emu)
# The card holds a pilot that an older version has saved, so the game writes at once after the start, before it has read a picture (the case of 2026-12-29).
# hang: the card loses its state in a written block and is silent until it is started again. sulk: it reports a write error and then refuses everything.
# With "once" it happens one time, else with every so many-th block: a card that fails with every block cannot be saved to, but the pictures must come back.
# slow: the card is busy for 2.5 seconds after a block; stuck: for ever. It must never be started again in that time (a fault, so the emulator's exit code is not 0).
# crash: the card's controller crashes (seen on the board on 2026-12-30); after 9 s it is taken out and put in again: then the game must save by itself. crashed: it stays in: no write command.
# other: another card is put in while a block is written: it must not get one single write command. pull: the card is out for three seconds.
V=$1; C=${2:-26123001}; W=/work/eslite; X=/b/cardfail-$V-$C; N=cardfail-$V-$C; D=/b/card/$N; S="python3 $W/tools/cardsaves.py"; mkdir -p $X; rm -f $X/*; cd $W; bad=0
bash tools/mkgame.sh $V $N > $X/mk.txt 2>&1 || { tail -5 $X/mk.txt; exit 1; }
$S put $D.img ${OLD:-/b/saves-rv32fc-h6/good.dat}; printf '9000 shot start\n10800 shot wait\n27000 shot end\n28000 end\n' > $X/ev.txt
run() { local n=$1; shift; cp --sparse=always $D.img $X/$n.img; nice timeout 110 ${EMU:-/b/emu5} $X/$n.img $D/ESLITE.BIN --core $C --seconds 45 --timed 1.09 --keep 1 --shots $X --log $X/$n.log --events <(sed "s/shot /shot $n-/; s/^27000/${E:-27}000/; s/^28000/$((${E:-27} + 1))000/" $X/ev.txt) "$@" > $X/$n.emu 2>&1; echo $? > $X/$n.exit; $S same $X/$n.img $D.img > $X/$n.same || echo WRONG >> $X/$n.same; }
say() { # name, wanted: SAVED or NOT; pictures must be there at the end (or, for another card, must not)
	local n=$1 want=$2 pics=$3 l=$X/$1.log; local got=NOT; grep -q "^SAVED" $l && got=SAVED; local miss=$(tac $l | grep -m1 -oE "[0-9]+ KB of pictures" | cut -d' ' -f1); local p=yes; [ "${miss:-0}" -gt 100 ] || p=no
	local ok=ok; [ $(cat $X/$n.exit) = 0 ] && [ $got = $want ] && [ $p = $pics ] && ! grep -q WRONG $X/$n.same || { ok=BAD; bad=1; }
	echo "$ok $n: exit $(cat $X/$n.exit), $(grep -hE '^SAVED|^NOT SAVED' $l | tail -1 | cut -c1-90) | pictures $p (${miss:-0} KB) | $(cat $X/$n.same | tr '\n' ' ')"; }
run plain & run hang --hang 1 --once 1 & run sulk --sulk 1 --once 1 & run middle --hang 150 --once 1 & run hang90 --hang 90 & run sulk150 --sulk 150 & run always --hang 1 & run slow --slow 90 & run stuck --stuck 90 & run dead --sulk 1 & wait
E=40 run crash --crash 1 --reseat 9000 & E=40 run crash90 --crash 90 --reseat 9000 & run crashed --crash 90 & wait
P=$(grep -oE "[0-9]+ blocks from the card" $X/plain.emu | head -1 | cut -d' ' -f1); run other --other 1 & run other90 --other 90 & run pull --pull $((P - 200)) & E=38 run pullload --pull $((P / 2 + 1)) & wait
for n in plain hang sulk middle hang90 sulk150 slow pull pullload crash crash90; do say $n SAVED yes; done; for n in always dead; do say $n NOT yes; done; for n in other other90 stuck crashed; do say $n NOT no; done
for n in hang sulk hang90 slow stuck other crash crashed; do echo "--- $n"; grep -hE "^CARD|^NOT|^SAVED|^STORE the" $X/$n.log | head -8 | cut -c1-150; done; rm -f $X/*.img; rm -rf $D $D.img; exit $bad
