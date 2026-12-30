#!/bin/bash
# Work container: the finished game memory and a card with it.   mkgame.sh VARIANT NAME [options of the game, e.g. --script game/scripts/round.txt]
# Result: /b/card/NAME (the files), /b/card/NAME.img (a FAT32 image for the emulator and the simulated chip). IMG=0: no image.
set -e; V=$1; N=$2; shift 2; W=/work/eslite; E=/b/eslite/build/$V/game.elf; D=/b/card/$N; mkdir -p $D /b/snap
[ -d /tmp/es ] || { mkdir -p /tmp/es; (cd /work/upstream/endless-sky && tar --exclude=.git -cf - .) | (cd /tmp/es && tar -xf -); }
ALIENS=data/_deprecated; for a in avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer; do ALIENS=$ALIENS,data/$a; done
cd /b/eslite; qemu-riscv32 $E -r /tmp/es --index $W/build/eslite-index.txt --exclude $ALIENS --sprites $W/assets/sprites.tsv --raw /b/raw --half-art --masks $W/assets/masks.tsv --art /b/art "$@" --snapshot /b/snap/$N.snap > /b/snap/$N.txt 2> /b/snap/$N.err || { tail -n 5 /b/snap/$N.txt; tail -n 5 /b/snap/$N.err; exit 1; }
grep READY /b/snap/$N.txt; python3 $W/tools/mkgame.py /b/snap/$N.snap $E $D --art /b/art/ART.PAK --saves --title "${TITLE:-$N}"
[ "${IMG:-1}" = 0 ] || python3 /work/soft/test/mkfat.py $D.img $D --mb 400 --per 8
