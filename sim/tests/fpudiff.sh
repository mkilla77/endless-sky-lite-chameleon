#!/bin/bash
# Show single differing cases of the FPU test: fpudiff.sh <cpu> <test index> <kind> [count]
cd /work/sim/tests
o=/tmp/d_$2_$3
riscv-none-elf-gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -DN=${4:-300} -DDUMP=$2 -DKIND=$3 /work/eslite/port/src/syscalls.c fpu.c -o $o.elf
../build/qemu-riscv32-vex $o.elf | grep -- '->' > $o.ref
../build/tb_$1 $o.elf out=$o.out > /dev/null; grep -- '->' $o.out > $o.sim
echo "test $2 kind $3: $(wc -l < $o.ref) cases, $(diff $o.ref $o.sim | grep -c '^<') differ"
paste -d' ' $o.ref <(awk '{print $5}' $o.sim) | awk '$5 != $6' | head -${5:-6}
