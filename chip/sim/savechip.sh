#!/bin/bash
# Simulation container, after "board.sh build": savechip.c on the exact chip from power-on, with normal cards and with bad ones.
# The card's image is compared afterwards with the independent reader eslite/tools/cardsaves.py: nothing outside the file may have changed.
set -e; cd "$(dirname "$0")"; R=$PWD/../..; T=/tmp/savechip; rm -rf $T; mkdir -p $T/card/ESLITE; P=riscv-none-elf-; F="-march=rv32imc_zicsr_zifencei -mabi=ilp32 -Os -DSD_WRITE -ffreestanding -nostdlib -fno-tree-loop-distribute-patterns -mno-relax -Wall -Wextra -Wno-misleading-indentation"
for f in $R/board/play/start.S savechip.c $R/soft/{sd,fat,save,clock}.c; do ${P}gcc $F -c $f -o $T/$(basename $f).o; done; ${P}gcc $F -T $R/board/kit/kit.ld -Wl,--no-warn-rwx-segments $T/{start.S,savechip.c,sd.c,fat.c,save.c,clock.c}.o -lgcc -o $T/p.elf; ${P}objcopy -O binary $T/p.elf $T/p.bin
python3 - $R $T <<'PY'
import sys; R, T = sys.argv[1:]; sys.path[:0] = [R + "/board", R + "/eslite/tools"]; import mkcard, mksaves
open(T + "/card/ESLITE.BIN", "wb").write(mkcard.program(open(R + "/board/kit/cardstart.bin", "rb").read() + open(T + "/p.bin", "rb").read())); open(T + "/card/ESLITE/SAVES.DAT", "wb").write(mksaves.empty()); open(T + "/card/ESLITE/ZZ.BIN", "wb").write(bytes(range(256)) * 100)
PY
python3 $R/soft/test/mkfat.py $T/a.img $T/card --mb 40 --pieces 3 > /dev/null
one() { set +e; local n=$1 port=$2 img=$3; shift 3; cp --sparse=always $T/$img.img $T/$n.img; timeout 280 nice /tmp/board/obj/board port=$port card=$T/$n.img keep=1 "$@" > $T/$n.out 2>&1 & local p=$!; python3 savechip.py $port "$n $*" $T/$n.out; local r=$?; kill $p 2>/dev/null; python3 $R/eslite/tools/cardsaves.py same $T/$n.img $T/$img.img > $T/$n.same || r=1; echo "   $(cat $T/$n.same); $(python3 $R/eslite/tools/cardsaves.py get $T/$n.img $T/$n.dat; python3 $R/eslite/tools/mksaves.py --show $T/$n.dat | tr '\n' ';')"; return $r; }
export R T; export -f one
one normal 5601 a > $T/1 2>&1 & one slow 5602 a busy=900 delay=30 access=900 clock=none > $T/2 2>&1 & one old 5603 a kind=1 clock=stopped > $T/3 2>&1 & one refuse 5604 a refuse=23 > $T/4 2>&1 & one garble 5605 a garble=17 clock=12h > $T/5 2>&1 & one cut 5606 a cutwrite=20 > $T/6 2>&1 & wait; cat $T/[1-6]
