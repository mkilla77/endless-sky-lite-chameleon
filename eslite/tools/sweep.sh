#!/bin/bash
# The Stage 1 measurement set. Run inside the gamecore-stage1 container.
cd /work/eslite
F10="--scenario fight --ships 10 --steps 600 --warmup 60"
F30="--scenario fight --ships 30 --steps 600 --warmup 60"
IDLE="--steps 300 --warmup 60"
C8="icache=8192 iways=1 dcache=8192 dways=1"
C16="icache=16384 iways=2 dcache=16384 dways=2"
C32="icache=32768 iways=2 dcache=16384 dways=2"
C32W4="icache=32768 iways=4 dcache=32768 dways=4"
C64="icache=65536 iways=4 dcache=32768 dways=4"
ALIENS="data/_deprecated,data/avgi,data/bunrodea,data/coalition,data/drak,data/gegno,data/hai,data/iije,data/incipias,data/kahet,data/korath,data/pug,data/quarg,data/remnant,data/rulei,data/sheragi,data/successors,data/vyrmeid,data/wanderer"
r() { tools/run.sh "$@"; }
r d_f10_c16 rv32d 1 $C16 -- $F10
r d_f10_c32 rv32d 1 $C32 -- $F10
r d_f10_c32w4 rv32d 1 $C32W4 -- $F10
r d_f10_c64 rv32d 1 $C64 -- $F10
r d_f30_c8 rv32d 1 $C8 -- $F30
r d_f30_c32 rv32d 1 $C32 -- $F30
r d_idle_c32 rv32d 1 $C32 -- $IDLE
r dc_f10_c8 rv32dc 1 $C8 -- $F10
r dc_f10_c16 rv32dc 1 $C16 -- $F10
r dc_f10_c32 rv32dc 1 $C32 -- $F10
r os_f10_c8 rv32d-Os 1 $C8 -- $F10
r os_f10_c32 rv32d-Os 1 $C32 -- $F10
r f_f10_c8 rv32f 1 $C8 -- $F10
r f_f10_c32 rv32f 1 $C32 -- $F10
r d_noimg rv32d 0 -- --steps 10 --warmup 1 --exclude images
r d_human rv32d 0 -- --steps 10 --warmup 1 --exclude $ALIENS
echo sweep done
