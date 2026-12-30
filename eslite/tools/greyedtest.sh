#!/bin/bash
# Work container: clicks, the wheel and keys on the settings that do nothing here (grey) may change nothing: greyedtest.sh   (on the checked PC version, tools/randomtest.sh build)
cd /work/eslite; S=${X:-/b/rt}/shots; rm -f $S/grey-*; bash tools/randomtest.sh scripts greyed || exit 1
python3 - $S <<'PY'
import struct, sys
def middle(name):   # the two halves of the panel and the buttons for the pages, without the moving stars
    b = open(f"{sys.argv[1]}/grey-{name}.bmp", "rb").read(); o, = struct.unpack_from("<I", b, 10); w, h = struct.unpack_from("<ii", b, 18); n = struct.unpack_from("<H", b, 28)[0] // 8; s = (w * n + 3) & ~3
    row = lambda x, y, c: b[o + ((h - 1 - y) if h > 0 else y) * s:][x * n:(x + c) * n]
    return b"".join(row(x, y, 185) for y in range(112, 440) for x in (207, 409)) + b"".join(row(145, t + y, 45) for t in (113, 144, 176, 207) for y in range(14))
bad = 0
for p in "first third audio controls works".split():
    same = middle(p + "1") == middle(p + "2"); right = same != (p == "works"); bad += not right
    print(f"{p:9} {'the same' if same else 'changed'}: {'right' if right else 'WRONG'}")
print("GREYED TEST:", "WRONG" if bad else "right"); sys.exit(bad > 0)
PY
