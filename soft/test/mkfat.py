#!/usr/bin/env python3
"""Makes FAT32 images for tests: mkfat.py OUT.img FOLDER [--mb 40] [--per 1] [--plain] [--scatter] [--v1] [--pieces N]
--per: sectors per cluster; --plain: no partition table; --scatter: the clusters of all files lie mixed up. --pieces: a file of 4 MB (SAVES.DAT) lies in
N pieces, mixed up. A sparse file, so a big card costs no space."""
import argparse, os, random, struct
ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("folder"); ap.add_argument("--mb", type=int, default=40); ap.add_argument("--per", type=int, default=1); ap.add_argument("--plain", action="store_true"); ap.add_argument("--scatter", action="store_true"); ap.add_argument("--pieces", type=int, default=1); a = ap.parse_args()
random.seed(5); total = a.mb * 2048; base = 0 if a.plain else 2048; size = total - base; res = 32; n = size // a.per; fs = (n + 2 + 127) // 128; clusters = (size - res - 2 * fs) // a.per; assert clusters >= 65525, "too few clusters for FAT32: more --mb or smaller --per"
free = list(range(3, clusters + 2)); used = 0; table = {0: 0x0FFFFFF8, 1: 0x0FFFFFFF}; out = open(a.out, "wb"); out.truncate(total * 512); cs = a.per * 512
def alloc(k):
    global used
    if a.scatter: # out of a small region, in random order
        r = free[:max(4 * k, 64)]; pick = random.sample(range(len(r)), k); c = [r[i] for i in pick]
        for i in sorted(pick, reverse=True): del free[i]
    elif a.pieces > 1 and k * cs == 4 << 20: # runs with holes between them, in random order
        cut = sorted(random.sample(range(1, k), a.pieces - 1)); runs = []; p = 0
        for x, y in zip([0] + cut, cut + [k]): runs.append(free[p:p + y - x]); p += y - x + 1
        random.shuffle(runs); c = [x for r in runs for x in r]; gone = set(c); free[:p] = [x for x in free[:p] if x not in gone]
    else: c = free[:k]; del free[:k]
    used += k; return c
def chain(c):
    for x, y in zip(c, c[1:] + [0x0FFFFFFF]): table[x] = y
def put(c, data):
    for i, x in enumerate(c): out.seek((base + res + 2 * fs + (x - 2) * a.per) * 512); out.write(data[i * cs:(i + 1) * cs])
def entry(name, attr, first, length, short): return short + struct.pack("<BBBHHHHHHHI", attr, 0, 0, 0, 0x5B97, 0x5B97, first >> 16, 0x8000, 0x5B97, first & 0xFFFF, length)
def names(name, taken): # long-name entries and the short name
    up = name.upper(); b, _, e = up.rpartition(".") if "." in up else (up, "", ""); ok = lambda s: all(c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-~!#$%&'()@^{}" for c in s)
    if up == name and len(b) <= 8 and len(e) <= 3 and ok(b) and ok(e) and b: s = (b.ljust(8) + e.ljust(3)).encode(); taken.add(s); return b"", s
    clean = lambda s: "".join(c for c in s if ok(c)); k = 1
    while True:
        s = (clean(b)[:7 - len(str(k))] + "~%d" % k).ljust(8) + clean(e)[:3].ljust(3); s = s.encode()
        if s not in taken: break
        k += 1
    taken.add(s); c = 0
    for x in s: c = (((c << 7) | (c >> 1)) + x) & 255
    w = [ord(x) for x in name]; w += [0] if len(w) % 13 else []; w += [0xFFFF] * (-len(w) % 13); r = b""; m = len(w) // 13
    for i in range(m, 0, -1): p = w[13 * (i - 1):13 * i]; r += struct.pack("<B5HBBB6HH2H", i | (64 if i == m else 0), *p[:5], 15, 0, c, *p[5:11], 0, *p[11:])
    return r, s
def folder(path, me, up):
    d = b"" if me == 2 else entry("", 16, me, 0, b".          ") + entry("", 16, 0 if up == 2 else up, 0, b"..         "); taken = set()
    if me == 2: d += entry("", 8, 0, 0, b"ESLITE TEST")
    items = sorted(os.listdir(path)); subs = []; d += b"\xE5" + b"DELETED TXT"[1:] + bytes(21)
    for x in items:
        p = os.path.join(path, x); l, s = names(x, taken)
        if os.path.isdir(p): c = alloc(1); subs.append((p, c)); d += l + entry(x, 16, c[0], 0, s)
        else:
            data = open(p, "rb").read(); c = alloc((len(data) + cs - 1) // cs) if data else []; chain(c); put(c, data); d += l + entry(x, 32, c[0] if c else 0, len(data), s)
    mine = first[me]; need = max(1, (len(d) + cs) // cs); mine += alloc(need - len(mine)) if need > len(mine) else []; chain(mine); put(mine, d.ljust(len(mine) * cs, b"\0"))
    for p, c in subs: first[c[0]] = c; folder(p, c[0], me)
first = {2: [2]}; folder(a.folder, 2, 2)
boot = bytearray(512); boot[0:3] = b"\xEB\x58\x90"; boot[3:11] = b"MSDOS5.0"; struct.pack_into("<HBHBHHBHHHII", boot, 11, 512, a.per, res, 2, 0, 0, 0xF8, 0, 63, 255, base, size); struct.pack_into("<IHHIHH", boot, 36, fs, 0, 0, 2, 1, 6); struct.pack_into("<BBBI11s8s", boot, 64, 128, 0, 0x29, 0x12345678, b"ESLITE TEST", b"FAT32   "); boot[510:] = b"\x55\xAA"
if base: mbr = bytearray(512); struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xFE\xFF\xFF", 12, b"\xFE\xFF\xFF", base, size); mbr[510:] = b"\x55\xAA"; out.seek(0); out.write(mbr)
info = bytearray(512); struct.pack_into("<I", info, 0, 0x41615252); struct.pack_into("<III", info, 484, 0x61417272, clusters - used - 1, 3); info[510:] = b"\x55\xAA"
for s in (0, 6): out.seek((base + s) * 512); out.write(boot); out.write(info)
t = [0] * (max(table) + 1)
for k, v in table.items(): t[k] = v
for f in range(2): out.seek((base + res + f * fs) * 512); out.write(struct.pack("<%dI" % len(t), *t))
print("%s: %d MB, %d clusters of %d bytes, %d used" % (a.out, a.mb, clusters, cs, used + 1))
