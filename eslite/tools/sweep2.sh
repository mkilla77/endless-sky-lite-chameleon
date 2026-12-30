#!/bin/bash
# Stage 1, second set: link-time optimisation, compressed instructions, subsets, map panel.
cd /work/eslite
F10="--scenario fight --ships 10 --steps 600 --warmup 60"
F30="--scenario fight --ships 30 --steps 600 --warmup 60"
IDLE="--steps 300 --warmup 60"
C8="icache=8192 iways=1 dcache=8192 dways=1"
C16="icache=16384 iways=2 dcache=16384 dways=2"
C32="icache=32768 iways=2 dcache=16384 dways=2"
ALIENS="data/_deprecated,data/avgi,data/bunrodea,data/coalition,data/drak,data/gegno,data/hai,data/iije,data/incipias,data/kahet,data/korath,data/pug,data/quarg,data/remnant,data/rulei,data/sheragi,data/successors,data/vyrmeid,data/wanderer"
r() { tools/run.sh "$@"; }
r l_f10_c8 rv32d-lto 1 $C8 -- $F10
r l_f10_c16 rv32d-lto 1 $C16 -- $F10
r l_f10_c32 rv32d-lto 1 $C32 -- $F10
r l_f30_c32 rv32d-lto 1 $C32 -- $F30
r l_idle_c32 rv32d-lto 1 $C32 -- $IDLE
r l_map_c32 rv32d-lto 1 $C32 -- --scenario map --steps 120 --warmup 10
r l_sol_c32 rv32d-lto 1 $C32 -- --system Sol --steps 1800 --warmup 600
r p_l_f30 rv32d-lto 0 profile=/work/eslite/results/p_l_f30.prof -- $F30
r h_noimg rv32d-heap 0 -- --steps 4 --warmup 1 --exclude images
r h_human rv32d-heap 0 -- --steps 4 --warmup 1 --exclude $ALIENS
echo sweep2 done
