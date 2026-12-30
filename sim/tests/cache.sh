#!/bin/bash
# Stress test of one simulated CPU's data cache against QEMU, with several seeds and memory speeds: cache.sh <cpu> [blocks of 1000 rounds]
cd /work/sim/tests; mkdir -p /tmp/cache; N=$1; B=${2:-300}; JOBS=${JOBS:-8}
i=0
for opts in "cpu=90 sdram=120 depth=8 ipre=1" "cpu=90 sdram=120" "cpu=100 sdram=133 depth=8 ipre=1" "cpu=133 sdram=100 depth=8" "cpu=60 sdram=133 depth=2 ipre=1" "cpu=90 sdram=120 depth=8 scan=0" "ideal=8" "ideal=30"; do
	i=$((i + 1))
	while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done
	( riscv-none-elf-gcc -march=rv32imafc_zicsr_zaamo_zalrsc -mabi=ilp32f -O2 -DSEED=$((i * 7919 + 13))u -DBLOCKS=$B /work/eslite/port/src/syscalls.c cache.c -o /tmp/cache/$i.elf
	../build/qemu-riscv32-vex /tmp/cache/$i.elf > /tmp/cache/$i.ref || exit 1
	../build/tb_$N /tmp/cache/$i.elf out=/tmp/cache/$i.out $opts > /tmp/cache/$i.log
	echo "$N, $opts: $(diff /tmp/cache/$i.ref /tmp/cache/$i.out | grep -c '^<') of $(wc -l < /tmp/cache/$i.ref) lines differ; $(grep -oE 'cycles [0-9]+' /tmp/cache/$i.log)" ) &
done; wait
