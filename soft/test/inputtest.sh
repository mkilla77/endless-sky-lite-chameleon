#!/bin/bash
# Work container: inputtest.c (keyboard, mouse) and sticktest.c (joysticks) with ../input.c, or with another file: inputtest.sh [FILE [ROUNDS]]. Eight parts at the same time.
set -e; cd "$(dirname "$0")"; F=$(realpath "${1:-../input.c}"); R=${2:-400}; X=$(mktemp -d /tmp/inputtest.XXXX); sed -E 's/__asm__ volatile\([^;]*\);//g; s/__attribute__\(\(interrupt\("machine"\), aligned\(4\)\)\)//; s/#include "input.h"/#include "..\/input.h"/' "$F" > $X/in.c
sed -E 's/__asm__ volatile\([^;]*\);//g' ../hw.h > $X/hw.h; cp ../input.h $X/; sed -i 's/"..\/input.h"/"input.h"/' $X/in.c
gcc -O2 -g -fsanitize=undefined -I$X -Wall -Wno-misleading-indentation -Wno-parentheses -Wno-unused "-DINPUT=\"$X/in.c\"" inputtest.c -o $X/t; bad=0
gcc -O2 -g -fsanitize=undefined -I$X -Wall -Wno-misleading-indentation -Wno-parentheses -Wno-unused "-DINPUT=\"$X/in.c\"" sticktest.c -o $X/s
for i in 1 2 3 4; do $X/t $((i * 100000)) $((R / 4)) > $X/$i.txt 2>&1 || echo WRONG >> $X/$i.txt & $X/s $((i * 100000)) $((R / 4)) > $X/s$i.txt 2>&1 || echo WRONG >> $X/s$i.txt & done; wait; cat $X/[1-4].txt $X/s[1-4].txt; grep -q "WRONG\|runtime error" $X/[1-4].txt $X/s[1-4].txt && bad=1; rm -r $X; [ $bad = 0 ] && echo "inputtest: all right"; exit $bad
