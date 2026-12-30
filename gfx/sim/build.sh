#!/bin/bash
# In the work container: gfx/sim/build.sh [name] [-Gparameter=value ...]   -> /tmp/gfx/<name>/tb
cd "$(dirname "$0")"; n=${1:-std}; shift
mkdir -p /tmp/gfx/$n; rm -f /tmp/gfx/$n/tb
verilator --cc --exe --build -j 8 -O3 --x-assign fast --x-initial fast -Wall -Wno-UNUSED -Wno-DECLFILENAME -Wno-WIDTH -Wno-PINCONNECTEMPTY -Wno-UNDRIVEN --top-module gfx_top "$@" \
  -CFLAGS "-O2 -std=c++17 -I$PWD/../../eslite/port/include" -Mdir /tmp/gfx/$n -o tb $PWD/../rtl/{ram2,afifo,sfifo,sdram_ctl,scanout,blitter,gfx_top}.sv $PWD/tb.cpp $PWD/../../eslite/port/src/BlitRef.cpp 2>&1 | grep -E "^%|error:|Error" | head -${LINES_MAX:-40}
ls -la /tmp/gfx/$n/tb
