#!/usr/bin/env python3
"""Makes the empty file for saved games, SAVES.DAT (4 MB), that the user copies ONCE into the folder ESLITE of the card:  mksaves.py FILE
Never copy it over a file that has saves in it. The format is described in soft/save.h.  mksaves.py --show FILE  says what a file holds."""
import os, struct, sys, zlib
SECTORS, FIRST, ROOM = 8192, 8, 4092
def empty():
    h = struct.pack("<5I", 0x56535345, 1, SECTORS, FIRST, ROOM).ljust(64, b"\0") + b"ENDLESS SKY LITE: SAVED GAMES. THE GAME WRITES INTO THIS FILE. COPY IT TO THE PC AS A BACKUP; DO NOT EDIT IT.\r\n"
    h = h.ljust(508, b"\0"); return (h + struct.pack("<I", zlib.crc32(h))).ljust(SECTORS * 512, b"\0")
def places(d): # [(place, number, data or None)]
    if len(d) != SECTORS * 512 or d[:508] != empty()[:508]: raise SystemExit("this is not a file for saved games")
    out = []
    for p in (0, 1):
        s = (FIRST + p * ROOM) * 512; h = d[s:s + 512]; m, v, number, n, c, place = struct.unpack_from("<6I", h)
        if m == 0x50535345 and v == 1 and place == p and struct.unpack_from("<I", h, 508)[0] == zlib.crc32(h[:508]) and 0 < n <= (ROOM - 1) * 512:
            x = d[s + 512:s + 512 + n]; out.append((p, number, x if zlib.crc32(x) == c else None))
    return out
def names(x): # what a save holds: the files' names and lengths (eslite/port/src/Files.cpp, PortPack)
    out = []; at = 8; last = x.rfind(b"\tend ")
    if not x.startswith(b"ESKEEP1\n") or last < 0: return ["not a save of this game"]
    while at < last: t = x.index(b"\t", at); e = x.index(b"\n", t); n = int(x[t + 1:e]); out.append("%s (%d)" % (x[at:t].decode("latin-1"), n)); at = e + 1 + n
    return out
if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--show":
        for p, number, x in places(open(sys.argv[2], "rb").read()) or [("-", 0, None)]: print("place", p, "save", number, "%d bytes: %s" % (len(x), ", ".join(names(x))) if x else "damaged or empty")
    elif len(sys.argv) == 2 and not sys.argv[1].startswith("-"):
        if os.path.exists(sys.argv[1]): raise SystemExit("there is already a file " + sys.argv[1])
        open(sys.argv[1], "wb").write(empty())
    else: raise SystemExit(__doc__)
