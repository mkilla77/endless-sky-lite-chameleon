#!/bin/bash
# FPU check of one simulated CPU against QEMU in 7 parts side by side: fpu.sh <cpu> [inputs per group]
cd /work/sim/tests; mkdir -p /tmp/fpu
part() {
	riscv-none-elf-gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -DN=$2 -DSTRIDE=7 -DFIRST=$3 -DSEED=$((77777 + $3))u /work/eslite/port/src/syscalls.c fpu.c -o /tmp/fpu/$3.elf
	../build/qemu-riscv32-vex /tmp/fpu/$3.elf > /tmp/fpu/$3.ref
	../build/tb_$1 /tmp/fpu/$3.elf out=/tmp/fpu/$3.out scan=0 > /tmp/fpu/$3.log || tail -3 /tmp/fpu/$3.log
	diff /tmp/fpu/$3.ref /tmp/fpu/$3.out | grep '^[<>]'
}
for i in 0 1 2 3 4 5 6; do part $1 ${2:-20000} $i & done; wait
echo "groups $(cat /tmp/fpu/?.ref | wc -l), different $(for i in 0 1 2 3 4 5 6; do diff /tmp/fpu/$i.ref /tmp/fpu/$i.out | grep '^<'; done | wc -l), inputs per group ${2:-20000}"
