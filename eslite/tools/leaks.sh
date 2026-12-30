#!/bin/bash
# Work container: who holds the memory after the long tour? First: fastbuild.sh native TAG=-leaks "OPT=-O1 -fno-omit-frame-pointer -DPORT_LEAKS" MAIN=game/game.cpp
LIMIT=95 TAIL=100 bash /work/eslite/tools/play.sh native-leaks long 2>&1 | grep "STATE\|END\|exit" | sed "s/.*system/system/; s/credits.*shots;/;/" | awk "NR%2==1" | tail -20
awk '/^LEAK/{b+=$2} END{print b/1024, "KB in the list"}' /b/leaks-long.txt
head -40 /b/leaks-long.txt | while read x bytes blocks a; do echo "== $bytes bytes, $blocks blocks: $(echo $a | xargs addr2line -Cfse /b/eslite/build/native-leaks/game.elf | awk 'NR%2==1' | grep -v '^_start\|^main\|Allocate\|operator new\|^std::\|__gnu\|void std\|??' | sed 's/(.*//' | head -4 | tr '\n' '<')"; done
