#!/usr/bin/env python3
"""For the tests: the file ESLITE/SAVES.DAT inside a FAT32 image, found without the game's own code.
  cardsaves.py get IMAGE FILE        copy it out           cardsaves.py put IMAGE FILE    write it into the image's file (same size)
  cardsaves.py same IMAGE ORIGINAL   both images must be equal but for that file from its sector 8 on (exit 1 if not); says how many sectors differ"""
import struct, sys
S = 512
def sectors(f):
    def at(s, n=1): f.seek(s * S); return f.read(n * S)
    b = at(0); base = struct.unpack_from("<I", b, 446 + 8)[0] if b[446 + 4] == 12 else 0; v = at(base)
    per, res, fats, size, root = v[13], struct.unpack_from("<H", v, 14)[0], v[16], struct.unpack_from("<I", v, 36)[0], struct.unpack_from("<I", v, 44)[0]; fat = base + res; data = fat + fats * size
    table = at(fat, size)
    def chain(c):
        r = []
        while 2 <= c < 0x0FFFFFF8: r += range(data + (c - 2) * per, data + (c - 1) * per); c = struct.unpack_from("<I", table, 4 * c)[0] & 0x0FFFFFFF
        return r
    c = root
    for name in (b"ESLITE     ", b"SAVES   DAT"):
        d = b"".join(at(s) for s in chain(c)); e = next(d[i:i + 32] for i in range(0, len(d), 32) if d[i:i + 11] == name and not d[i + 11] & 8); c = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]; size = struct.unpack_from("<I", e, 28)[0]
    return chain(c)[:(size + S - 1) // S]
what, image, other = sys.argv[1:4]
if what == "get":
    with open(image, "rb") as f, open(other, "wb") as o:
        for s in sectors(f): f.seek(s * S); o.write(f.read(S))
elif what == "put":
    d = open(other, "rb").read()
    with open(image, "r+b") as f:
        l = sectors(f); assert len(d) == len(l) * S, "wrong size"
        for i, s in enumerate(l): f.seek(s * S); f.write(d[i * S:(i + 1) * S])
elif what == "same":
    with open(image, "rb") as a, open(other, "rb") as b:
        may = set(sectors(b)[8:]); b.seek(0); n = bad = at = 0; M = 1 << 20
        while True:
            x, y = a.read(M), b.read(M)
            if x != y:
                for i in range(0, max(len(x), len(y)), S):
                    if x[i:i + S] != y[i:i + S]: n += 1; bad += (at + i) // S not in may
            if not x and not y: break
            at += M
    print("%d sectors differ, %d of them outside the file for saved games%s" % (n, bad, ": WRONG" if bad else "")); sys.exit(1 if bad else 0)
