#!/bin/bash
# Work container: Escape on a planet opens the menu once, whatever the mouse does while the game saves: escapetest.sh VARIANT [core number]
# Five rounds (game/scripts/escape.events): quiet, mouse moving, mouse moving all the time, mouse buttons, Escape held for 3 s. Each round is right when the
# game saves exactly once. (Build h6: the release of the key was lost among the mouse's bytes, and the menu opened and closed for ever.)
V=$1; C=${2:-26122901}; W=/work/eslite; X=/b/escape-$V-$C; N=escape-$V; mkdir -p $X; rm -rf $X/*; cd $W
[ "${CARD:-1}" = 0 ] || bash tools/mkgame.sh $V $N --script $W/game/scripts/escape.txt > $X/card.txt 2>&1 || { cat $X/card.txt; exit 1; }
cp --sparse=always /b/card/$N.img $X/card.img
nice ${EMU:-/b/emu5} $X/card.img /b/card/$N/ESLITE.BIN --core $C --keep 1 --mouse --seconds ${T:-90} --timed 1.09 --events $W/game/scripts/escape.events --shots $X --log $X/log.txt > $X/emu.txt 2>&1; e=$?; rm -f $X/card.img
all=$(sed '1,/END of the script/d' $X/log.txt | grep -c "^SAVED"); left=$(grep -o "[0-9]* events left" $X/emu.txt); fails=$(grep -c "SCRIPT FAILED\|NOT SAVED\|FAULT\|STOPPED" $X/log.txt)
echo "$V, core $C: $all saves for 5 presses, $left, exit $e, $fails faults"; [ "$all" = 5 ] && [ "$left" = "0 events left" ] && [ $e = 0 ] && [ $fails = 0 ] && echo "ESCAPE TEST: right" || { echo "ESCAPE TEST: WRONG"; exit 1; }
