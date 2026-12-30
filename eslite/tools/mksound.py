#!/usr/bin/env python3
"""Endless Sky's own sounds for the core:  mksound.py SOUNDS_FOLDER OUT_FOLDER   (it only reads the first folder)
Every WAV (44.1 kHz, 16 bits, mono) becomes 22.05 kHz, 16 bits, in the form of a picture in ART.PAK (tools/art/mkart.cpp: 512 bytes head, 1024 bytes empty,
then the samples as "tiles" of 32 bytes), so that port/src/PortStore.cpp fetches them from the card like pictures. The names are "sound:NAME", loops "loop:NAME".
OUT/sound.bin, OUT/sound.tsv (sectors from 0). The fast versions (@3x) are left out: the core has no fast-forward. tools/mergeart.sh puts them behind the pictures.
The filter is tools/half.c, compiled on the spot."""
import ctypes, os, struct, subprocess, sys, tempfile, wave
MAGIC = 0x31545241; HERE = os.path.dirname(os.path.abspath(__file__))

def fnv(s):
    h = 2166136261
    for c in s.encode(): h = (h ^ c) * 16777619 & 0xFFFFFFFF
    return h

def main():
    src, out = sys.argv[1:]; body = []; rows = []; sector = 0; seconds = 0; seen = {}
    lib = os.path.join(tempfile.mkdtemp(), "half.so"); subprocess.run(["gcc", "-O2", "-shared", "-fPIC", os.path.join(HERE, "half.c"), "-o", lib, "-lm"], check=True); half = ctypes.CDLL(lib).half
    for d, _, fs in sorted(os.walk(src)):
        for f in sorted(fs):
            stem, ext = os.path.splitext(f)
            if ext != ".wav" or "@3x" in stem: continue
            with wave.open(os.path.join(d, f)) as w:
                assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, 44100), f; n = w.getnframes(); x = w.readframes(n); n = len(x) // 2
            loop = stem.endswith("~"); name = os.path.relpath(os.path.join(d, stem.rstrip("~")), src).replace(os.sep, "/"); buf = ctypes.create_string_buffer((n + 1) // 2 * 2); half(x, n, int(loop), buf); y = buf.raw; seconds += n / 44100
            y = y[:len(y) // 32 * 32] if loop else y + bytes(-len(y) % 32)    # whole lines of 32 bytes
            full = ("loop:" if loop else "sound:") + name; h = fnv(full); assert h not in seen, full; seen[h] = 1; n = len(y) // 32; assert 0 < n < 65536, full
            rec = struct.pack("<2I", MAGIC, h).ljust(1536, b"\0") + y; rec += bytes(-len(rec) % 512); rows.append("%s\t8 4 %d %d %d" % (full, n, sector, len(y))); body.append(rec); sector += len(rec) // 512
    os.makedirs(out, exist_ok=True); open(os.path.join(out, "sound.bin"), "wb").write(b"".join(body)); open(os.path.join(out, "sound.tsv"), "w", newline="\n").write("\n".join(rows) + "\n")
    print("%d sounds, %.0f seconds, %d bytes" % (len(rows), seconds, sector * 512))
main()
