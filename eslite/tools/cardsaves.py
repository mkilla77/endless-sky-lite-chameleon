#!/usr/bin/env python3
"""For the tests: the file ESLITE/SAVES.DAT inside a FAT32 image, found without the game's own code.
  cardsaves.py get IMAGE FILE        copy it out           cardsaves.py put IMAGE FILE    write it into the image's file (same size)
  cardsaves.py same IMAGE ORIGINAL   both images must be equal but for that file from its sector 8 on, and the date in its entry in the folder (exit 1 if not);
                                     says how many sectors differ, and the date
  cardsaves.py find IMAGE FILE       the same as get for a card whose folder is damaged: looks through the whole image for the file's first sector (reads only;
                                     the file must lie in one piece, as Windows puts it on a card with room)"""
import struct, sys, zlib
S = 512; entry = 0 # entry: where the file's entry in the folder lies
def sectors(f):
    global entry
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
        l = chain(c); d = b"".join(at(s) for s in l); i = next(i for i in range(0, len(d), 32) if d[i:i + 11] == name and not d[i + 11] & 8); e = d[i:i + 32]; entry = l[i // S] * S + i % S; c = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]; size = struct.unpack_from("<I", e, 28)[0]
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
        may = set(sectors(b)[8:]); b.seek(0); n = bad = at = 0; M = 1 << 20; dated = ""
        while True:
            x, y = a.read(M), b.read(M)
            if x != y:
                for i in range(0, max(len(x), len(y)), S):
                    if x[i:i + S] != y[i:i + S]:
                        n += 1; s = (at + i) // S; o = entry % S
                        if s == entry // S and all(x[i + k] == y[i + k] or k - o in (18, 19, 22, 23, 24, 25) for k in range(S)): t, d = struct.unpack_from("<2H", x, i + o + 22); u = struct.unpack_from("<H", x, i + o + 18)[0]; dated = ", dated %d-%02d-%02d %02d:%02d:%02d%s" % ((d >> 9) + 1980, d >> 5 & 15, d & 31, t >> 11, t >> 5 & 63, (t & 31) * 2, "" if u == d else " BUT LAST USED ON ANOTHER DAY")
                        else: bad += s not in may
            if not x and not y: break
            at += M
    print("%d sectors differ, %d of them outside the file for saved games%s%s" % (n, bad, dated, ": WRONG" if bad else "")); sys.exit(1 if bad else 0)
elif what == "find":
    with open(image, "rb") as f:
        n = 0
        while True:
            f.seek(n); d = f.read((1 << 24) + S)
            if len(d) < S: sys.exit("no file for saved games found")
            i = -1
            while (i := d.find(struct.pack("<5I", 0x56535345, 1, 8192, 8, 4092), i + 1)) >= 0:
                if (n + i) % S == 0 and len(d) >= i + S and zlib.crc32(d[i:i + 508]) == struct.unpack_from("<I", d, i + 508)[0]:
                    f.seek(n + i); open(other, "wb").write(f.read(8192 * S)); print("found at sector %d" % ((n + i) // S)); sys.exit(0)
            n += 1 << 24
