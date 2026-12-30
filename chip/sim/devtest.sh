#!/bin/bash
# The whole chip with boot ROM, USB link, SPI, PS/2, timer and sound (work container): [CL=2] devtest.sh
set -eu; cd "$(dirname "$0")"; V=${CL:+-GCL=$CL}; B=/tmp/devtest${CL:-}; mkdir -p $B; R=$PWD/../..
riscv-none-elf-gcc -march=rv32imf_zicsr -mabi=ilp32f -O2 -nostdlib -ffreestanding -Wl,-Ttext=0x10000 -Wl,--section-start=.init=0x10000 -Wl,-Ttext=0x10100 -Wl,--no-warn-rwx-segments devstart.S devprog.c -o $B/p.elf; riscv-none-elf-objcopy -O binary $B/p.elf $B/p.bin
sed -E '/lastStage(Instruction|Pc|IsFiring) /! s#/\* *verilator public *\*/##; s#/\* *verilator public *\*/#/* verilator public_flat_rd */#' ../../cpu/gen/VxP.v > $B/VxP.v
verilator --cc --exe --build -j 4 -O3 --x-assign fast --x-initial fast --noassert -Wno-fatal -Wno-lint -Wno-style --prefix Vchip --top-module chip -GINIT=100 $V '-GROM="/work/chip/rom/rom.hex"' --Mdir $B/obj -CFLAGS "-O2 -std=gnu++20" \
	$B/VxP.v ../rtl/*.sv $R/gfx/rtl/{ram2,afifo,sfifo,sdram_ctl,scanout,blitter,gfx_top}.sv $PWD/devtest.cpp -o devtest > $B/log 2>&1 || { grep -E "rror" $B/log | head -20; exit 1; }
r=0; for p in long short none; do echo "== the PLL's answer: $p"; PLL=$p timeout 200 $B/obj/devtest $B/p.bin || r=1; done; exit $r
