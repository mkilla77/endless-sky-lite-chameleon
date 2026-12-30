#!/bin/bash
# Work container: do two versions play exactly the same game? Every step's state (ships, shots, effects, random numbers) and the script's pictures ("shot"). VARIANT: rv32fc... in QEMU (without pictures) or the folder /b/<VARIANT> of a PC version (tools/randomtest.sh build), with pictures.   samegame.sh VARIANT1 VARIANT2 SCRIPT...
# Logs /b/same. Only for versions that draw the same screens: a new line on a settings page is a difference in the pictures of that page.
A=$1; B=$2; shift 2; mkdir -p /b/same; W=/work/eslite; cd /b/eslite
ALIENS=data/_deprecated; for a in avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer; do ALIENS=$ALIENS,data/$a; done
O="-r /tmp/es --index $W/build/eslite-index.txt --exclude $ALIENS --sprites $W/assets/sprites.tsv --raw /b/raw --half-art --masks $W/assets/masks.tsv --art /b/art"
one() { V=$1; s=$2; G="qemu-riscv32 build/$V/game.elf"; [ -d /b/$V ] && { cd /b/$V; G=build/native/game.elf; }; X=/b/same/$s-$V; R=3; rm -f $X.* $X/*.bmp; mkdir -p $X; while [ $R = 3 ]; do timeout ${LIMIT:-300} nice $G $O --script $W/game/scripts/$s.txt --shots $X --resume $X.keep --seed 5 --hash >> $X.log 2>> $X.err; R=$?; done; rm -f $X.keep; grep "^H " $X.log > $X.hash; (cd $X && md5sum *.bmp >> $X.hash 2>/dev/null); echo "$s $V: exit $R, $(grep -c ^H $X.hash) steps, $(ls $X | grep -c bmp) pictures $(grep -hE "SCRIPT FAILED|ERROR" $X.log | head -2)"; }
for s in "$@"; do one $A $s & one $B $s & done; wait
for s in "$@"; do cmp -s /b/same/$s-$A.hash /b/same/$s-$B.hash && [ -s /b/same/$s-$A.hash ] && echo "$s: THE SAME" || echo "$s: DIFFERENT: $(cmp /b/same/$s-$A.hash /b/same/$s-$B.hash 2>&1 | tail -1), first: $(diff /b/same/$s-$A.hash /b/same/$s-$B.hash | sed -n 2p)"; done
