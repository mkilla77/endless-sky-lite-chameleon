#!/bin/bash
# Work container: savetest.c on images with the save file in 1, 2, 7, 64 and more pieces, with small and large clusters, and on cards where it cannot be used.
set -e; cd "$(dirname "$0")"; T=/tmp/savetest; rm -rf $T; mkdir -p $T/{full,none,short,wrong}/ESLITE; F="-O2 -g -Wall -Wextra -Wno-misleading-indentation -DSD_WRITE"; D="IO(o)=(*(volatile unsigned *)&(unsigned){0})"; gcc $F "-D$D" -o $T/t savetest.c ../save.c ../fat.c & gcc $F "-D$D" -fsanitize=address,undefined -o $T/ta savetest.c ../save.c ../fat.c & wait
python3 ../../eslite/tools/mksaves.py $T/full/ESLITE/SAVES.DAT; for d in full none short wrong; do head -c 300000 /dev/urandom > $T/$d/ESLITE/OTHER.BIN; head -c 70000 /dev/urandom > $T/$d/first.bin; done
head -c 4000000 $T/full/ESLITE/SAVES.DAT > $T/short/ESLITE/SAVES.DAT; head -c 4194304 /dev/urandom > $T/wrong/ESLITE/SAVES.DAT
mk() { python3 mkfat.py $T/$1.img $T/$2 "${@:3}" > /dev/null; }
mk one full --per 1; mk two full --per 8 --mb 300 --pieces 2 & mk seven full --per 1 --pieces 7 & mk most full --per 4 --mb 140 --pieces 64 & mk many full --per 4 --mb 140 --pieces 65 & mk plain full --per 2 --mb 80 --plain --pieces 3 & mk scatter full --scatter & mk none none & mk short short & mk wrong wrong & wait
R=${1:-12}; for i in one two seven most plain; do timeout 100 $T/t $T/$i.img $R > $T/$i.txt 2>&1 || echo "$i WRONG" >> $T/$i.txt & done; timeout 100 $T/ta $T/seven.img 2 > $T/checked.txt 2>&1 || echo "WRONG" >> $T/checked.txt & wait; cat $T/{one,two,seven,most,plain,checked}.txt | tail -40; if grep -q "WRONG" $T/*.txt; then exit 1; fi
for i in many scatter none short wrong; do timeout 20 $T/t $T/$i.img 1 && { echo "$i: must be refused"; exit 1; } || [ $? = 2 ]; done; echo "savetest: all right"
