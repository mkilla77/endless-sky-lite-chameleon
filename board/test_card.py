#!/usr/bin/env python3
"""Checks the files made by mkcard.py (board/card) against the scenes in board/scenes, with its own reader of the format: every byte that
menu.c puts into memory must be the scene's, only the 64 or fewer marks in the code are different (they become calls). Also ESLITE.BIN and the sounds."""
import os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import es
D = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "card"); bad = 0
def say(name, ok, text): global bad; bad += not ok; print("%-22s %s  %s" % (name, "ok    " if ok else "FAILED", text))
def mix(b):
    h = 0x811C9DC5
    for w in struct.unpack("<%dI" % (len(b) // 4), b): h = (h ^ w) * 0x01000193 & 0xFFFFFFFF
    return h
for n in ("F10A", "SOLA", "IDLE"):
    p = os.path.join(D, "ESLITE", n + ".GAM"); f = open(p, "rb").read(); h = struct.unpack_from("<10I", f, 0); j, data = es.container(n.lower() + ".pak"); ok = h[0] == 0x31475345 and h[1] == len(j["blocks"]); size = 0; calls = 0; right = sums = True
    for i, x in enumerate(j["blocks"]):
        at, ln, pos, want = struct.unpack_from("<4I", f, 128 + 16 * i); d = f[pos:pos + ln]; e = data[x["pos"]:x["pos"] + x["len"]]; sums &= mix(d) == want; ok &= at == x["at"] and ln == x["len"] == len(d) and pos % 512 == 0; size += ln
        was = bytearray(e)
        for a, k in j["marks"]:
            if at <= a < at + ln: right &= struct.unpack_from("<I", e, a - at)[0] == 0x2013 | k << 20; struct.pack_into("<I", was, a - at, 0x73); calls += 1
        right &= was == d
    table = [struct.unpack_from("<2I", f, 512 + 8 * i) for i in range(h[7])]; right &= calls == len(table) and table == [tuple(x) for x in j["marks"]]
    say(n + ".GAM", ok and sums and right and h[2:7] == tuple(j[k] for k in ("gp", "a0", "pc", "brk", "hwRun")), "%d blocks, %.1f MB as in the scene, checksums %s, %d marks" % (h[1], size / 1e6, "right" if sums else "WRONG", len(table)))
    top = max(x["at"] + x["len"] for x in j["blocks"] if x["at"] < 0x1D60000); say(n + " and the sounds", max(top, j["brk"]) <= 0x1D60000 and not any(x["at"] < 0x1D70000 and x["at"] + x["len"] > 0x1D60000 for x in j["blocks"]), "the game's memory ends at %07x, the sounds are at 1d60000-1d70000" % max(top, j["brk"]))
b = open(os.path.join(D, "ESLITE.BIN"), "rb").read(); w = struct.unpack_from("<6I", b, 0); kit = open(os.path.join(HERE, "kit", "kit.bin"), "rb").read()
say("ESLITE.BIN", w[0] == 0x31425345 and w[5] == mix(b[512:512 + w[2]]) and b[512 + 64:512 + 64 + len(kit)] == kit and w[1] == w[3] == 0x10000, "%d bytes, holds today's kit.bin" % len(b))
for n in ("LASER.WAV", "EXPLODE.WAV", "ENGINE~.WAV"):
    import wave; r = wave.open(os.path.join(D, "ESLITE", "SOUND", n)); raw = open(os.path.join(D, "ESLITE", "SOUND", n), "rb").read(); k = raw.index(b"data") + 8
    say(n, r.getnchannels() == 1 and r.getsampwidth() == 2 and r.getframerate() == 24000 and k % 512 == 0, "%.2f s, 24 kHz, 16 bits, samples from byte %d" % (r.getnframes() / 24000, k))
print("CARD FILES", "FAILED" if bad else "passed"); sys.exit(bool(bad))
