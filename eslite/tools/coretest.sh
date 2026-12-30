#!/bin/bash
# Work container: a script of game/scripts played by the core's version of the game in the fast emulator (board/emu), from a card image, as on the real board.
#   coretest.sh VARIANT SCRIPT|- SECONDS [options of the emulator]      "-": no script, input by --events. It ends when the script ends. KEEP=1: keep the card image, or use it again. AS=-x: a second run of the same script at the same time.
# Result: results/play/core-<script>.txt (the game's log), pictures build/shots/core-<script>
V=$1; S=$2; T=$3; shift 3; W=/work/eslite; N=$(basename $S .txt); O=(); if [ "$S" = - ]; then N=plain; else O=(--script $W/game/scripts/$N.txt); fi; B=$W/build/shots/core-$N$AS; L=$W/results/play/core-$N$AS.txt; mkdir -p $B $W/results/play; rm -f $B/*.bmp
[ -n "$KEEP" ] && [ -f /b/card/$N$AS.img ] || bash $W/tools/mkgame.sh $V $N$AS "${O[@]}" > /b/card-$N$AS.txt 2>&1 || { tail -n 20 /b/card-$N$AS.txt; exit 1; }
[ "$S" = - ] || { printf 'log END of the script\n+300 end\n' > /b/end-$N$AS.txt; set -- --events /b/end-$N$AS.txt "$@"; }
r=0; ${EMU:-/b/emu5} /b/card/$N$AS.img /b/card/$N$AS/ESLITE.BIN --seconds $T --shots $B --log $L "$@" > $L.emu || r=$?
echo "== $N: exit $r"; grep -E "SCRIPT|ERROR|FAULT|STOPPED|END|WARN|could not" $L | tail -n ${TAIL:-8}; grep TIME $L | tail -n 1; tail -n ${LAST:-3} $L.emu; [ -n "$KEEP" ] || rm -rf /b/card/$N$AS /b/card/$N$AS.img; exit $r
