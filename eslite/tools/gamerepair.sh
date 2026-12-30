#!/bin/bash
# Work container: a build after a small repair, with the training and the order of the functions of the build before: gamerepair.sh -OLD -NEW   (J=<jobs>)
# A new training would change the speed of the battles by chance (up to 2 %). Result: /b/eslite/build/rv32fcNEW/game.elf, tools/orderNEW.txt.
set -e; A=$1; N=$2; W=/work/eslite; V=rv32fc; P=$W/build/pgo-data; X=/b/order$N; D=/b/eslite/build/$V$N; cd $W
[ -d $P/$V$A-train ] && [ -f tools/order$A.txt ]; rm -rf "$P/$V$N-train"; mkdir -p $P/$V$N-train $X
for f in $P/$V$A-train/*.gcda; do cp -p "$f" "$P/$V$N-train/$(basename "$f" | sed "s/#build#[^#]*-train#/#build#$V$N-train#/")"; done
[ $(ls $P/$V$N-train | wc -l) = $(ls $P/$V$N-train | grep -c -- "#$V$N-train#") ] || { echo "the names of the training files are not right"; exit 1; }; bash tools/gamebuild.sh use $N
cp tools/order$A.txt tools/order$N.txt; bash /work/sim/cache/syms.sh $D/game.elf > $X/syms; cp $D/game.elf $D/game-before.elf
python3 tools/orderld.py make tools/order$N.txt $X/syms $D/game.map > $D/order.ld
riscv-none-elf-g++ -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -Wl,--gc-sections -Wl,--section-ordering-file=$D/order.ld -Wl,-Map,$D/game.map $D/ltrans/*.o $D/gen/float/port/src/softfloat_fast.o $D/soft/*.o -o $D/game.elf -lm
FIRST=0x$(riscv-none-elf-nm -n --defined-only $D/game.elf | awk '$2 ~ /[tT]/ {print $1; exit}'); bash /work/sim/cache/syms.sh $D/game.elf > $X/syms; python3 tools/orderld.py check tools/order$N.txt $X/syms $FIRST; ls -l $D/game.elf
