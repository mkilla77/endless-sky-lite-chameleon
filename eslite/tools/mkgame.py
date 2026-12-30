#!/usr/bin/env python3
"""Makes the card files of the playable game (step 3d):  mkgame.py SNAPSHOT GAME.elf FOLDER [--es /tmp/es] [--art ART.PAK] [--title TEXT]
FOLDER/ESLITE.BIN          the loader (board/play), started by the core's boot program
FOLDER/ESLITE/GAME.GAM     the finished game memory (from a snapshot, port/src/PortSnapshot.cpp)
FOLDER/ESLITE/DATA.PAK     the game's text files, which it reads again while it runs: "ESD1", number, {hash of the full name, place, length} sorted by hash
FOLDER/ESLITE/ART.PAK      the pictures (tools/art/mkart)
FOLDER/ESLITE/COPYRIGHT.TXT, CREDITS.TXT, LICENSE.TXT   who made what, unchanged from Endless Sky
FOLDER/ESLITE/SAVES.DAT    only with --saves and if there is none yet: the empty file for saved games (mksaves.py). NOT made otherwise: whoever copies
                           this folder onto a card in use (the updater) must never put an empty file over somebody's pilots
FOLDER/ESLITE/README.TXT   what this version changed, and the keys (game/card-readme.txt)"""
import argparse, os, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); BOARD = os.path.join(HERE, "..", "..", "board"); sys.path[:0] = [BOARD, HERE]; import es, mkcard, mksaves
MAGIC = 0x32475345; TOP = 0x1D80000; STACK = 0x1FB0000

def fnv(name):
    h = 2166136261
    for c in name.encode(): h = (h ^ c) * 16777619 & 0xFFFFFFFF
    return h

def symbol(elf, name):
    for l in subprocess.run(["riscv-none-elf-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        if l.split()[-1] == name: return int(l.split()[0], 16)
    raise SystemExit("no %s in %s" % (name, elf))

def gam(snap, elf, title):
    f = open(snap, "rb").read(); magic, gp, a0, pc, heap, n = struct.unpack_from("<6I", f); assert magic == 0x50414E53; p = 24; blocks = []
    for _ in range(n): a, k = struct.unpack_from("<2I", f, p); d = f[p + 8:p + 8 + k]; assert len(d) == k; p += 8 + k; k0 = a & 3; assert not k0; assert a < 0x2000000, "the stack lies too high"; blocks.append((a, d + bytes(-len(d) % 4)))
    assert p == len(f) and blocks[0][0] + len(blocks[0][1]) <= TOP and blocks[1][0] >= STACK and blocks[1][0] + len(blocks[1][1]) <= 0x2000000, [(hex(a), len(d)) for a, d in blocks]
    pos = 1024; table = body = b""; total = 0
    for a, d in blocks: table += struct.pack("<4I", a, len(d), pos, es.mix(es.words(d))); total += len(d); d += bytes(-len(d) % 512); body += d; pos += len(d)
    h = struct.pack("<8I", MAGIC, len(blocks), gp, a0, pc, heap, symbol(elf, "hwRun"), total).ljust(64, b"\0") + title.upper().encode()[:63].ljust(64, b"\0") + table; return h.ljust(1024, b"\0") + body

def data(root):
    names = [os.path.join(root, n) for n in ("credits.txt", "keys.txt", "copyright", "license.txt") if os.path.exists(os.path.join(root, n))]
    for d, _, fs in os.walk(os.path.join(root, "data")): names += [os.path.join(d, f) for f in fs if f.endswith(".txt")]
    e = sorted((fnv(n), n) for n in names); assert len({h for h, _ in e}) == len(e); pos = (8 + 12 * len(e) + 511) // 512 * 512; head = struct.pack("<2I", 0x31445345, len(e)); body = b""
    parts = []
    for h, n in e: d = open(n, "rb").read(); head += struct.pack("<3I", h, pos, len(d)); d += bytes(-len(d) % 512); parts.append(d); pos += len(d)
    return head.ljust((8 + 12 * len(e) + 511) // 512 * 512, b"\0") + b"".join(parts), len(e)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--saves", action="store_true"); ap.add_argument("snapshot"); ap.add_argument("elf"); ap.add_argument("folder"); ap.add_argument("--es", default="/tmp/es"); ap.add_argument("--art"); ap.add_argument("--title", default="ES-LITE"); a = ap.parse_args()
    d = os.path.join(a.folder, "ESLITE"); os.makedirs(d, exist_ok=True); put = lambda p, b: (open(p, "wb").write(b), print("%-28s %10d bytes" % (os.path.relpath(p, a.folder), len(b))))
    s = open(os.path.join(BOARD, "kit", "cardstart.bin"), "rb").read(); k = open(os.path.join(BOARD, "play", "loader.bin"), "rb").read(); assert len(s) == 64 and len(k) <= 0xB000
    put(os.path.join(a.folder, "ESLITE.BIN"), mkcard.program(s + k)); put(os.path.join(d, "GAME.GAM"), gam(a.snapshot, a.elf, a.title)); b, n = data(a.es); put(os.path.join(d, "DATA.PAK"), b); print("%d text files" % n)
    if a.art: t = os.path.join(d, "ART.PAK"); os.path.exists(t) and os.remove(t); os.link(a.art, t); print("%-28s %10d bytes" % ("ESLITE/ART.PAK", os.path.getsize(a.art)))
    if a.saves and not os.path.exists(os.path.join(d, "SAVES.DAT")): put(os.path.join(d, "SAVES.DAT"), mksaves.empty())
    for x, y in (("copyright", "COPYRIGHT.TXT"), ("credits.txt", "CREDITS.TXT"), ("license.txt", "LICENSE.TXT")):
        if os.path.exists(os.path.join(a.es, x)): put(os.path.join(d, y), open(os.path.join(a.es, x), "rb").read())
    put(os.path.join(d, "README.TXT"), open(os.path.join(HERE, "..", "game", "card-readme.txt"), "rb").read())
if __name__ == "__main__": main()
