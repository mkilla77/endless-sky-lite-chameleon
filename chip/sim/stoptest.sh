#!/bin/bash
# Stopping the CPU at random moments (work container): stoptest.sh [seeds] [rounds]
set -eu; cd "$(dirname "$0")"; B=/tmp/stoptest; mkdir -p $B; R=$PWD/../..
riscv-none-elf-gcc -march=rv32im_zicsr -mabi=ilp32 -O2 -nostdlib -ffreestanding -Wl,-Ttext=0x100 -Wl,--section-start=.init=0 -Wl,--no-warn-rwx-segments stopprog.c -o $B/p.elf; riscv-none-elf-objcopy -O binary $B/p.elf $B/p.bin
sed -E '/lastStage(Instruction|Pc|IsFiring) /! s#/\* *verilator public *\*/##; s#/\* *verilator public *\*/#/* verilator public_flat_rd */#' ../../cpu/gen/VxP.v > $B/VxP.v
verilator --cc --exe --build -j 4 -O3 --x-assign fast --x-initial fast --noassert -Wno-fatal -Wno-lint -Wno-style --prefix Vchip --top-module chip -GBOOT=0 -GINIT=100 '-GROM="/work/chip/rom/rom.hex"' --Mdir $B/obj -CFLAGS "-O2 -std=gnu++20" \
	$B/VxP.v ../rtl/*.sv $R/gfx/rtl/{ram2,afifo,sfifo,sdram_ctl,scanout,blitter,gfx_top}.sv $PWD/stoptest.cpp -o stoptest > $B/log 2>&1 || { grep -E "rror" $B/log | head -20; exit 1; }
r=0; for s in ${1:-1 2 3 4}; do timeout 300 $B/obj/stoptest $B/p.bin seed=$s rounds=${2:-400} & done; for j in $(jobs -p); do wait $j || r=1; done; exit $r
