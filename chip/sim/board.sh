#!/bin/bash
# The simulated board for the PC tool (work container): board.sh build | board.sh run <port> [options of board.cpp]
set -eu; cd "$(dirname "$0")"; B=/tmp/board; R=$PWD/../..
case $1 in
build)
	mkdir -p $B; one() { verilator --cc --exe --build -j 4 -O3 --x-assign fast --x-initial fast --noassert -Wno-fatal -Wno-lint -Wno-style --prefix Vchip --top-module chip -GINIT=100 '-GROM="/work/chip/rom/rom.hex"' --Mdir $B/obj$1 -CFLAGS "-O3 -march=native -std=gnu++20" \
		$R/cpu/gen/VxP.v ../rtl/*.sv $R/gfx/rtl/{ram2,afifo,sfifo,sdram_ctl,scanout,blitter,gfx_top}.sv $PWD/board.cpp -o board > $B/log 2>&1 || { grep -E "rror" $B/log | head -20; exit 1; }; }
	one ""; ls -la $B/obj/board ;;
run) P=$2; shift 2; exec $B/obj/board port=$P "$@" ;;
esac
