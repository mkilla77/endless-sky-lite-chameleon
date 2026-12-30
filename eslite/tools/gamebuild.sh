#!/bin/bash
# Work container: the optimised build of the playable game for the core, everything inside the container's own file system (/b/eslite).
#   gamebuild.sh train NAME     instrumented build and the training run (game/scripts/train.txt), profiles in /work/eslite/build/pgo-data/rv32fcNAME
#   gamebuild.sh use NAME [order file]   the final build with them, functions in the order of the file -> /b/eslite/build/rv32fcNAME/game.elf
# Compiler options as chip/sim/firmware.sh. J=<jobs>.
set -e; STEP=$1; N=$2; ORDER=${3:-tools/order-opt7.txt}; W=/work/eslite; V=rv32fc; T=$V$N-train; F=$V$N; J=${J:-6}; M="VARIANT=$V FLOAT=1 MAIN=game/game.cpp"; X="-fno-unroll-loops -fno-peel-loops -fno-tracer -fno-unswitch-loops -fno-split-loops -fno-ipa-cp-clone"
cd $W; python3 -I tools/floatport.py | tail -n 1; mkdir -p /b/eslite
for d in src port bench game tools Makefile gen; do tar -cf - --exclude='*.o' $d | tar -C /b/eslite -xf - --keep-newer-files 2>/dev/null || true; done; cd /b/eslite
case $STEP in
train)
	rm -rf build/$T $W/build/pgo-data/$T; mkdir -p $W/build/pgo-data/$T
	make $M OPT="-O2 -flto=auto -DES_HW" TAG=$N-train PGO=gen -j$J > /b/make-$T.log 2>&1 || { grep -E "rror" /b/make-$T.log | head; exit 1; }
	ALIENS=data/_deprecated; for a in avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer; do ALIENS=$ALIENS,data/$a; done
	time SMOOTH=1 qemu-riscv32 build/$T/game.elf -r /tmp/es --index $W/build/eslite-index.txt --exclude $ALIENS --sprites $W/assets/sprites.tsv --raw /b/raw --half-art --masks $W/assets/masks.tsv --art /b/art --script $W/game/scripts/train.txt > /b/train$N.txt 2> /b/train$N.err || true
	grep -E "STATE|SCRIPT|^END|READY" /b/train$N.txt | cut -c1-160; find $W/build/pgo-data/$T -name '*.gcda' | wc -l ;;
use)
	D=/b/eslite/build/$F; P=$W/build/pgo-data/$F; rm -rf $P $D/ltrans; mkdir -p $P $D
	for f in $W/build/pgo-data/$T/*.gcda; do cp -p "$f" "$P/$(basename "$f" | sed "s/#$T#/#$F#/")"; done
	rm -f $D/game.elf; time LTO_KEEP=$D/ltrans make $M OPT="-O2 -flto=$J -DES_HW $X" TAG=$N PGO=use LINK="-ffunction-sections -fdata-sections -B/b/eslite/tools/ltokeep/" -j$J > $D/build.log 2>&1 || { grep -E "rror" $D/build.log | head; exit 1; }
	(echo ".text : {"; sed 's/.*/ *(.text.hot.& .text.&)/' $W/$ORDER; echo " *(.text.hot .text.hot.*)"; echo "}") > $D/order.ld
	riscv-none-elf-g++ -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -Wl,--gc-sections -Wl,--section-ordering-file=$D/order.ld -Wl,-Map,$D/game.map $D/ltrans/*.o $D/gen/float/port/src/softfloat_fast.o $D/soft/*.o -o $D/game.elf -lm; ls -l $D/game.elf | awk '{print $5, $9}' ;;
esac
