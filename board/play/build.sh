#!/bin/bash
# The loader of the playable game (work container): build.sh -> loader.bin. eslite/tools/mkgame.py puts it on the card.
set -eu; cd "$(dirname "$0")"; P=riscv-none-elf-; F="-march=rv32imc_zicsr_zifencei -mabi=ilp32 -Os -ffreestanding -nostdlib -fno-tree-loop-distribute-patterns -mno-relax -Wall -Wextra -Wno-misleading-indentation"
O=/tmp/playobj; mkdir -p $O; for f in start.S loader.c ../../soft/{sd,fat,text}.c; do ${P}gcc $F -c $f -o $O/$(basename $f).o; done
${P}gcc $F -T ../kit/kit.ld -Wl,--no-warn-rwx-segments $O/{start.S,loader.c,sd.c,fat.c,text.c}.o -lgcc -o $O/loader.elf; ${P}objcopy -O binary $O/loader.elf loader.bin; ${P}size $O/loader.elf; ls -l loader.bin
