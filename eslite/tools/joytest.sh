#!/bin/bash
# Work container: the joystick with bad contacts, short touches and opposite directions, at the pins of the core: joytest.sh VARIANT [core number]   (needs an emulator with the timer: /b/emu8)
V=$1; C=${2:-26122901}; W=/work/eslite; X=/b/joy-$V-$C; N=joypins-$V-$C; mkdir -p $X; rm -rf $X/*; cd $W
bash tools/mkgame.sh $V $N --script $W/game/scripts/joypins.txt > $X/card.txt 2>&1 || { cat $X/card.txt; exit 1; }
nice ${EMU:-/b/emu8} /b/card/$N.img /b/card/$N/ESLITE.BIN --core $C --mouse --seconds 120 --timed 1.09 --events $W/game/scripts/joypins.events --shots $X --log $X/log.txt > $X/emu.txt 2>&1; e=$?; rm -rf /b/card/$N /b/card/$N.img
gaps=$(grep -o "[0-9]* short gaps" $X/log.txt | awk '{n += $1} END {print n + 0}'); left=$(grep -o "[0-9]* events left" $X/emu.txt); fails=$(grep -c "SCRIPT FAILED\|SCRIPT unknown\|NOT SAVED\|FAULT\|STOPPED" $X/log.txt)
grep "SCRIPT FAILED" $X/log.txt | sort | uniq -c | head; echo "$V, core $C: $gaps gaps bridged, $left, exit $e, $fails faults"; [ $gaps -ge 40 ] && [ "$left" = "0 events left" ] && [ $e = 0 ] && [ $fails = 0 ] && echo "JOYSTICK TEST: right" || { echo "JOYSTICK TEST: WRONG"; exit 1; }
