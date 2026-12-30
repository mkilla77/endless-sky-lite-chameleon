#!/bin/bash
# Work container: play a script with the game program (game/Script.h).
#   [LIMIT=seconds] play.sh native|rv32fc... SCRIPT [options of the game]      pictures: build/shots/<script>/
# Uses the human part of the game's data, the real ship images and outlines, if they are there.
V=$1; S=/work/eslite/game/scripts/$(basename $2 .txt).txt; shift 2; W=/work/eslite; N=$(basename $S .txt); mkdir -p $W/build/shots/$N $W/results/play; cd /b/eslite
[ -d /tmp/es ] || { mkdir -p /tmp/es; (cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -); }
[ -d /b/raw/images/font ] || { mkdir -p /b/raw/images; cp -r $W/assets/raw/images/font /b/raw/images/; }
ALIENS=data/_deprecated; for a in avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer; do ALIENS=$ALIENS,data/$a; done
O=(-r /tmp/es --index $W/build/eslite-index.txt --exclude $ALIENS --sprites $W/assets/sprites.tsv --raw /b/raw --half-art)
[ -f $W/assets/masks.tsv ] && O+=(--masks $W/assets/masks.tsv); [ -f /b/art/ART.PAK ] && O+=(--art /b/art)
Q=; [[ $V = native* ]] || Q=qemu-riscv32
rm -f $W/build/shots/$N/*.bmp
mkdir -p /b/state; rm -f $W/results/play/$N-$V.crash; K=/b/state/$N-$V; rm -f $K; L=$W/results/play/$N-$V; : > $L.txt; : > $L.err; R=3
while [ $R = 3 ]; do timeout ${LIMIT:-600} $Q build/$V/game.elf "${O[@]}" --script $S --shots $W/build/shots/$N --resume $K "$@" >> $L.txt 2>> $L.err; R=$?; grep -qs "CHECK FAILED" $L.txt $L.err && R=5; done # 3: the game memory must be loaded again
grep -q CRASH $L.err && grep -oE "\(\+0x[0-9a-f]+\)|\[0x[0-9a-f]+\]" $L.err | grep "(+" | tr -d "()+" | head -30 | xargs addr2line -Cfpse build/$V/game.elf > $L.crash
grep "^LEAK" $L.err > /b/leaks-$N.txt; sed -i "/^LEAK/d" $L.err
grep -E "SCRIPT|STATE|READY|END|ERROR|SHOT|RELOAD" $W/results/play/$N-$V.txt | tail -${TAIL:-25}; echo "$N on $V: exit $R"; [ -s $W/results/play/$N-$V.err ] && tail -${ERRS:-6} $W/results/play/$N-$V.err; exit $R
