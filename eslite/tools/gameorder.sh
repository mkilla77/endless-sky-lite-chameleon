#!/bin/bash
# Work container: the best order of the hot functions for a finished build (gamebuild.sh use NAME), then that build linked again with it.
#   gameorder.sh NAME [seconds of the search]     traces from the fast emulator with its timing model (/b/emu5, board/emu) -> tools/order-NAME.txt, /b/eslite/build/rv32fcNAME/game.elf
# Three moments to learn from, three others to test with (columns after "test:"): 1.00 = as linked before.
set -e; N=$1; T=${2:-60}; W=/work/eslite; F=rv32fc$N; D=/b/eslite/build/$F; O=$W/tools/order$N.txt; X=/b/order$N; mkdir -p $X; cd $W
[ -x /b/layout ] || g++ -O2 -std=c++20 -pthread /work/sim/cache/layout.cpp -o /b/layout
for s in battle battle10; do [ -f /b/card/$s$N.img ] || bash tools/mkgame.sh $F $s$N --script $W/game/scripts/$s.txt > $X/$s.card 2>&1 & done; wait
trace() { /b/emu5 /b/card/$1$N.img /b/card/$1$N/ESLITE.BIN --seconds $(( ($2 + $3) / 1000 + 1 )) --timed 1.09 --trace $2:$3:$X/$1-$2 --log /dev/null > $X/$1-$2.txt; }
trace battle 40000 1500 & trace battle10 40000 1500 & trace battle10 30000 1500 & trace battle 46000 1000 & trace battle10 42500 1000 & trace battle 58000 1000 & wait
bash /work/sim/cache/syms.sh $D/game.elf > $X/syms; FIRST=0x$(riscv-none-elf-nm -n --defined-only $D/game.elf | awk '$2 ~ /[tT]/ {print $1; exit}')
BASE=${BASE:-$FIRST}; echo "the ordered functions start at $BASE"; export BASE
/b/layout $X/syms $T ${J:-12} $O $X/battle-40000,$X/battle10-40000,$X/battle10-30000 $X/battle-46000,$X/battle10-42500,$X/battle-58000
cp $D/game.elf $D/game-before.elf
python3 $W/tools/orderld.py make $O $X/syms $D/game.map > $D/order.ld
riscv-none-elf-g++ -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -Wl,--gc-sections -Wl,--section-ordering-file=$D/order.ld -Wl,-Map,$D/game.map $D/ltrans/*.o $D/gen/float/port/src/softfloat_fast.o $D/soft/*.o -o $D/game.elf -lm; ls -l $D/game.elf | awk '{print $5, $9}'
bash /work/sim/cache/syms.sh $D/game.elf > $X/syms; python3 $W/tools/orderld.py check $O $X/syms $BASE; rm -f $X/battle*-*000 $X/battle*-*500
