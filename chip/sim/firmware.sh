#!/bin/bash
# Both versions of the firmware for the joint simulation (in the work container, about 15 minutes with J=5):
#   rv32fc-float-hw8    writes the hardware's command lists (ES_HW)      rv32fc-float-ref8   the same source, lists for BlitRef: the reference
set -e; cd /work/eslite; export J=${J:-5}; X="-fno-unroll-loops -fno-peel-loops -fno-tracer -fno-unswitch-loops -fno-split-loops -fno-ipa-cp-clone"
XOPT=-DES_HW XRUN=--half-art bash tools/pgo.sh -float-pgo8 rv32fc 1 train
XOPT=-DES_HW bash tools/relayout.sh compile rv32fc-float-hw8 rv32fc-float-pgo8 $X; bash tools/relayout.sh link rv32fc-float-hw8 tools/order-opt7.txt
bash tools/relayout.sh compile rv32fc-float-ref8 rv32fc-float-pgo8 $X; bash tools/relayout.sh link rv32fc-float-ref8 tools/order-opt7.txt
