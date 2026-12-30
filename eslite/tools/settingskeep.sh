#!/bin/bash
# Work container: do changed settings, keys and sound sliders live on - after a second pilot and after switching off and on?  settingskeep.sh VARIANT [core number]
# (scripts settings1.txt, settings2.txt; the middle of the six pages must be the same picture each time)
V=$1; C=${2:-26123001}; W=/work/eslite; X=/b/setkeep-$V-$C; E=${EMU:-/b/emu5}; S="python3 $W/tools/cardsaves.py"; mkdir -p $X; rm -rf $X/*; cd $W
for n in 1 2; do bash tools/mkgame.sh $V settings$n-$V-$C --script $W/game/scripts/settings$n.txt > $X/card$n.txt 2>&1 & done; wait
printf 'log END of the script\n+300 end\n' > $X/end.txt
for n in 1 2; do cp --sparse=always /b/card/settings$n-$V-$C.img $X/$n.img; [ $n = 2 ] && $S get $X/1.img $X/1.dat && $S put $X/2.img $X/1.dat
nice $E $X/$n.img /b/card/settings$n-$V-$C/ESLITE.BIN --core $C --seconds 150 --timed 1.09 --events $X/end.txt --shots $X --log $X/$n.log --keep 1 > $X/$n.emu 2>&1 || echo "part $n: exit $?"; done
grep -h "SCRIPT FAILED\|NOT SAVED\|FAULT\|STOPPED" $X/?.log; grep -c "^SAVED" $X/1.log | sed 's/$/ saves in part 1/'; rm -f $X/*.img /b/card/settings?-$V-$C.img
python3 - $X <<'PY'
import struct, sys
bad = 0
def middle(name):   # the two halves of the panel, without the moving stars around and between them
    b = open(f"{sys.argv[1]}/{name}.bmp", "rb").read(); o, = struct.unpack_from("<I", b, 10); w, h = struct.unpack_from("<ii", b, 18); n = struct.unpack_from("<H", b, 28)[0] // 8; s = (w * n + 3) & ~3
    return b"".join(b[o + ((h - 1 - y) if h > 0 else y) * s:][x * n:(x + 185) * n] for y in range(112, 440) for x in (207, 409))
for page in "controls stick page1 page2 page3 audio".split():
    a, b, c = (middle(f"set-{k}-{page}") for k in "abc"); bad += (a != b) + (a != c)
    print(f"{page:9} after a second pilot: {'the same' if a == b else 'LOST'}, after switching off and on: {'the same' if a == c else 'LOST'}")
print("SETTINGS TEST:", "WRONG" if bad else "right"); sys.exit(bad > 0)
PY
