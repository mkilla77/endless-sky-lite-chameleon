#!/bin/bash
# Work container: random keys, clicks and drags on every screen, on a PC version of the game that checks every read of a list (-D_GLIBCXX_ASSERTIONS).
#   randomtest.sh build                 the PC version from the sources, in its own folder /b/natC (about a minute)
#   randomtest.sh FIRST LAST [ACTIONS]  one play per number, J=8 at a time; the same number is always the same play (/b/rt/N.txt). Lists every play that ended wrongly
#   randomtest.sh scripts NAME...       the scripts of game/scripts on this version
#   CHECK=1: the original code runs next to every exact shortcut (--check)
W=/work/eslite; N=${N:-/b/natC}; X=${X:-/b/rt}; mkdir -p $N $X; cd $W
ALIENS=data/_deprecated; for a in avgi bunrodea coalition drak gegno hai iije incipias kahet korath pug quarg remnant rulei sheragi successors vyrmeid wanderer; do ALIENS=$ALIENS,data/$a; done
export X N O="-r /tmp/es --index $W/build/eslite-index.txt --exclude $ALIENS --sprites $W/assets/sprites.tsv --raw /b/raw --half-art --masks $W/assets/masks.tsv --art /b/art${CHECK:+ --check yes}"
if [ "$1" = build ]; then
	set -e; python3 -I tools/floatport.py | tail -n 1; tar -cf - --exclude='*.o' src port bench game tools Makefile gen | tar -C $N -xf -; cd $N
	nice make VARIANT=native MAIN=game/game.cpp OPT="-O1 -g1 -D_GLIBCXX_ASSERTIONS" -j${J:-12} > /b/natC.log 2>&1 || { grep -E "rror" /b/natC.log | head; exit 1; }
	ls -l build/native/game.elf | awk '{print $5, $9}'; exit
fi
# 0: the script came to its end; 4: the game was left by Quit. All else is a fault.
one() {
	local s=$1 f=$2 R=3; rm -f $X/$s.keep; : > $X/$s.log; : > $X/$s.err; mkdir -p $X/shots; cd $N
	while [ $R = 3 ]; do timeout ${LIMIT:-60} nice build/native/game.elf $O --script $f --shots $X/shots --resume $X/$s.keep --seed 5 >> $X/$s.log 2>> $X/$s.err; R=$?; grep -qs "CHECK FAILED" $X/$s.log $X/$s.err && R=5; done # --check ends with 3, too
	if { [ $R = 0 ] || [ $R = 4 ]; } && ! grep -qE "ERROR|SCRIPT FAILED|SCRIPT unknown" $X/$s.log; then echo ok; rm -f $X/$s.log $X/$s.err $X/$s.keep; return; fi
	echo "BAD $s: exit $R | $(grep -hE "Assertion|ERROR|SCRIPT|CHECK FAILED" $X/$s.log $X/$s.err | head -1 | grep -oE "ERROR.*|SCRIPT.*|CHECK FAILED.*|_Tp = [^;]*|Assertion.*" | tr '\n' ' ' | cut -c1-160) | $(grep -A40 CRASH $X/$s.err | grep -oE "\(\+0x[0-9a-f]+\)" | tr -d "()+" | xargs -r addr2line -Cfse build/native/game.elf | paste - - | grep -E "\.(cpp|h):[0-9]" | grep -vE "stl_|game.cpp|optional|std::" | awk '{print $NF}' | head -5 | tr '\n' ' ')"
}
export -f one
if [ "$1" = scripts ]; then shift; for s in "$@"; do echo "$s $W/game/scripts/$s.txt"; done | xargs -P ${J:-8} -L 1 bash -c 'echo "$0 $(one $0 $1)"'; exit; fi
python3 - $1 $2 ${3:-250} $X <<'PY'
import random, sys
first, last, actions = map(int, sys.argv[1:4])
KEYS = "Up Down Left Right Up Down Left Right Return Return Return Escape Escape Tab Space Delete Backspace Home End PageUp PageDown - = 0 1 2 3 9 F1 F5".split() + list("abcdefghijklmnoprstuvwxyz")
NEW = "nohelp\nkey n\nwait 10\nkey s\nwait 20\ntext Mia\nkey Tab\ntext Test\nkey Return\nwait 20\nkey Return\nwait 20\ncredits 9000000\n"
BUY = "key b\nwait 10\nkey Return\nwait 20\n"
PORT = "key l\nwait 20\ntalk\n"
FLY = NEW + "key Right\nwait 6\nkey Right\nwait 6\n" + BUY + PORT + "key d\nwait 60\ntalk\nuntil flying 600\n"
STARTS = ["nohelp\n", "", NEW + PORT, NEW + "key Right\nwait 6\n" + BUY + PORT, NEW + BUY * 3 + PORT + "explore\n",
	FLY + "explore\n", FLY + "wait 60\nfleet Large Southern Pirates 5 ahead\nwait 60\n"]
for n in range(first, last + 1):
	r = random.Random(n); out = [f"# random play {n}", STARTS[n % len(STARTS)]]; held = []
	place = lambda: f"{r.randint(-512, 511)} {r.randint(-384, 383)}"
	for _ in range(actions):
		k = r.random()
		if k < .55: out.append("key " + r.choice(KEYS))
		elif k < .63: key = r.choice(KEYS); out += ["down " + key, "up " + key]	# the next action comes in the same picture
		elif k < .67 and not held: held = [r.choice(["Left Ctrl", "Left Shift"])]; out.append("down " + held[0])
		elif k < .80: out.append("click " + place() + (" right" if r.random() < .15 else ""))
		elif k < .83: out.append("double " + place())
		elif k < .91: a, b = r.randint(-500, 500), r.randint(-370, 370); out.append(f"drag {a} {b} {a + r.randint(-150, 150)} {b + r.randint(-150, 150)}")
		elif k < .95: out.append("move " + place())
		elif k < .97: out.append("wheel " + r.choice(["1", "-1"]))
		elif k < .98: out.append(f"joy {r.randint(1, 4)} {r.randint(0, 127) & r.randint(0, 127)} {r.randint(1, 60)}")
		else: out.append("text " + r.choice(["12", "Bob", "7", "a b", "99999999"]))
		if held and r.random() < .4: out.append("up " + held.pop())
		if r.random() < .3: out.append("wait " + str(r.choice([1, 3, 10, 40])))
	out += ["up " + h for h in held] + ["wait 5", "quit"]
	open(f"{sys.argv[4]}/{n}.txt", "w").write("\n".join(out) + "\n")
PY
seq $1 $2 | xargs -P ${J:-8} -I{} bash -c 'one {} $X/{}.txt' > $X/result.txt; echo "$(grep -c ^ok $X/result.txt) plays right, $(grep -c ^BAD $X/result.txt) wrong"; grep ^BAD $X/result.txt | sort -t'|' -k3 | head -${SHOW:-30}; ! grep -q ^BAD $X/result.txt
