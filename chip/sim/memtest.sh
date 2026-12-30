#!/bin/bash
# Random test of the memory unit (work container): [CL=2] chip/sim/memtest.sh [seeds] [bench options]
cd "$(dirname "$0")"; V=${CL:+-GCL=$CL}; B=/tmp/memtest${CL:-}; mkdir -p $B; rm -f $B/memtest; R=../..
verilator --cc --exe --build -j 4 -O3 --x-assign fast --x-initial fast -Wno-fatal -Wno-lint -Wno-style --top-module memtop $V -CFLAGS "-O2 -std=c++17" -Mdir $B -o memtest $PWD/memtop.sv $PWD/../rtl/cpumem.sv $PWD/$R/gfx/rtl/{ram2,afifo,sfifo,sdram_ctl,scanout,blitter,gfx_top}.sv $PWD/memtest.cpp 2>&1 | grep -E "^%Err|error" | head -20
[ -x $B/memtest ] || exit 1
for s in ${1:-1 2 3 4}; do $B/memtest seed=$s ${2:-} ${3:-} & done; wait
