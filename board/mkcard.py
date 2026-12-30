#!/usr/bin/env python3
"""Makes the files for the SD card: mkcard.py [FOLDER] [--only idle,f10a,sola]   (default folder: board/card)

Copy everything in FOLDER to the root of a FAT32 card: ESLITE.BIN (the test kit with its menu, started by the core without a PC) and the folder ESLITE
with the three game scenes (about 30 MB each), three sounds and a small file with a long name. The sounds are computed here, nothing is copied from the game.
"""
import argparse, json, math, os, random, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import es
HERE = es.HERE

def program(image, entry=0x10000, a0=0x44524143, at=0x10000): # the format the boot program loads (chip/rom/card.c)
    image += bytes(-len(image) % 4); return struct.pack("<6I", 0x31425345, at, len(image), entry, a0, es.mix(es.words(image))).ljust(512, b"\0") + image + bytes(-len(image) % 512)

def kit():
    k = open(os.path.join(HERE, "kit", "kit.bin"), "rb").read(); s = open(os.path.join(HERE, "kit", "cardstart.bin"), "rb").read(); assert len(s) == 64 and len(k) <= 0xB000; return program(s + k)

def fnv(data): # as menu.c does it, byte by byte
    h = 0x811C9DC5
    for c in data: h = (h ^ c) * 0x01000193 & es.MASK
    return h

def game(j, data): # a .GAM file (menu.c, struct game) from a scene of es.py
    blocks = [(x["at"], data[x["pos"]:x["pos"] + x["len"]]) for x in j["blocks"]]; code = bytearray(blocks[0][1]); base = blocks[0][0]; marks = j["marks"]; assert len(marks) < 64 and len(blocks) <= 8
    for p, i in marks: assert struct.unpack_from("<I", code, p - base)[0] == 0x00002013 | i << 20; struct.pack_into("<I", code, p - base, 0x00000073)
    blocks[0] = (base, bytes(code)); pos = 1024; table = b""; body = b""
    for at, d in blocks: assert not (at | len(d)) & 3; table += struct.pack("<4I", at, len(d), pos, es.mix(es.words(d))); d += bytes(-len(d) % 512); body += d; pos += len(d)
    state = "".join(x + "\n" for x in j["steps"]).encode(); title = j["what"].upper().encode(); assert len(title) < 64
    h = struct.pack("<10I", 0x31475345, len(blocks), j["gp"], j["a0"], j["pc"], j["brk"], j["hwRun"], len(marks), len(j["steps"]), fnv(state)).ljust(64, b"\0") + title.ljust(64, b"\0") + table.ljust(384, b"\0") + b"".join(struct.pack("<2I", p, i) for p, i in marks).ljust(512, b"\0")
    assert len(h) == 1024; return h + body

def wav(rate, samples): # the samples begin at a multiple of 512 (a "pad " piece in front), so that the card's copy unit can put them straight into memory
    d = struct.pack("<%dh" % len(samples), *[max(-32768, min(32767, round(x))) for x in samples]); body = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, 2 * rate, 2, 16); pad = 512 - 8 - len(body) - 8 - 8; body += b"pad " + struct.pack("<I", pad) + bytes(pad) + b"data" + struct.pack("<I", len(d)); assert len(body) + 8 == 512
    return b"RIFF" + struct.pack("<I", len(body) + len(d)) + body + d

def sounds():
    random.seed(1); R = 24000; tau = 2 * math.pi # 24 kHz: two outputs per sample, no jitter
    n = 6000; laser = [12000 * math.exp(-i / 1500) * math.sin(tau * (1800 * i / R - 450 * (i / R) ** 2 * 6)) for i in range(n)]
    n = 30000; low = 0; boom = []
    for i in range(n): low += (random.uniform(-1, 1) - low) * (0.25 * math.exp(-i / 9000) + 0.02); boom.append(60000 * low * math.exp(-i / 7000) * min(1, i / 60))
    n = 9600; noise = [0.0] * n; parts = [(k, 9000 / (1 + (k / 60) ** 1.5) * random.uniform(0.3, 1), random.uniform(0, tau)) for k in range(16, 400, 4)] # whole periods only: the loop has no seam
    hum = [sum(a * math.sin(tau * k * i / n + p) for k, a, p in parts) * 0.12 for i in range(n)]
    return {"LASER.WAV": wav(R, laser), "EXPLODE.WAV": wav(R, boom), "ENGINE~.WAV": wav(R, hum)}

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("folder", nargs="?", default=os.path.join(HERE, "card")); ap.add_argument("--only", default="f10a,sola,idle"); a = ap.parse_args()
    d = os.path.join(a.folder, "ESLITE"); os.makedirs(os.path.join(d, "SOUND"), exist_ok=True); put = lambda p, b: (open(p, "wb").write(b), print("%-60s %9d bytes" % (os.path.relpath(p, a.folder), len(b))))
    put(os.path.join(a.folder, "ESLITE.BIN"), kit()); random.seed(7)
    for n, b in sounds().items(): put(os.path.join(d, "SOUND", n), b)
    put(os.path.join(d, "A test file with a long name.dat"), random.Random(7).randbytes(300000))
    for n in a.only.split(","):
        if n: j, data = es.container(n + ".pak"); put(os.path.join(d, n.upper() + ".GAM"), game(j, data))
if __name__ == "__main__": main()
