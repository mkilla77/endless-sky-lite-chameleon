#!/bin/bash
# The board's test data (work container): build.sh frames | build.sh scene "f10a sola idle"
# A scene needs: chip/sim/snapb (snapshots with the stack in the last 64 KB, see board/README.md), /tmp/ref/<part> (chip/sim/run.sh, REF=only) and /tmp/end_<part>.snap
set -eu; cd "$(dirname "$0")"; g++ -O2 -std=gnu++20 -Wall -I../../eslite/port/include pack.cpp ../../eslite/port/src/BlitRef.cpp -o /tmp/pack
case $1 in frames) python3 pack.py frames ;; scene) for s in $2; do python3 pack.py scene $s & done; wait ;; esac
