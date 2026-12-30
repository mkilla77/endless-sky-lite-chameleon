#!/bin/bash
# Programs for the board (work container): kit.bin (kit.c) and coremark.bin (CoreMark as a function for the kit's command 10)
set -eu; cd "$(dirname "$0")"; P=riscv-none-elf-; F="-march=rv32im_zicsr_zifencei -mabi=ilp32 -O2 -ffreestanding -nostdlib -fno-tree-loop-distribute-patterns -mno-relax -Wall -Wextra -Wno-misleading-indentation"
O=/tmp/kitobj; mkdir -p $O; for f in start.S kit.c; do ${P}gcc $F -c $f -o $O/$f.o; done; for f in menu.c ../../soft/{sd,fat,text,input,snd}.c; do ${P}gcc $F -march=rv32imc_zicsr_zifencei -Os -c $f -o $O/$(basename $f).o; done
${P}gcc $F -T kit.ld -Wl,--no-warn-rwx-segments $O/start.S.o $O/kit.c.o $O/{menu,sd,fat,text,input,snd}.c.o -lgcc -o /tmp/kit.elf; ${P}objcopy -O binary /tmp/kit.elf kit.bin; ${P}nm /tmp/kit.elf | grep -E " (_end|_bss)$"; ${P}size /tmp/kit.elf; ls -l kit.bin
# the same compiler options as in stage 2 (sim/tests/coremark.sh)
C=/work/sim/coremark; ${P}gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O3 -funroll-loops -finline-functions -falign-functions=16 -falign-jumps=4 -falign-loops=4 -mno-relax -nostartfiles -DHAS_PRINTF=0 -DHAS_FLOAT=0 -DPERFORMANCE_RUN=1 -DITERATIONS=0 \
	-include coremark_port.h -DCLOCKREG=0xF0000018 '-DFLAGS_STR="-O3"' -I$C/simple -I$C -T coremark.ld $C/core_*.c coremark.c -o /tmp/coremark.elf; ${P}objcopy -O binary /tmp/coremark.elf coremark.bin; ${P}size /tmp/coremark.elf
echo "{\"at\": 1048576, \"entry\": $((0x$(${P}nm /tmp/coremark.elf | awk '$3=="coremark"{print $1}'))), \"result\": $(((0x$(${P}nm /tmp/coremark.elf | awk '$3=="_end"{print $1}') + 63) & ~63))}" | tee coremark.json
${P}gcc -march=rv32im_zicsr_zifencei -mabi=ilp32 -nostdlib -mno-relax -Wl,-Ttext=0x10000 -Wl,--build-id=none cardstart.S -o /tmp/cs.elf; ${P}objcopy -O binary /tmp/cs.elf cardstart.bin; [ $(stat -c %s cardstart.bin) = 64 ]
