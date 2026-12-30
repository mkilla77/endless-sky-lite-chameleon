#!/usr/bin/env python3
"""Tests of flash.py without a device: a fake chacocmd with a 16 MB flash chip that reads its arguments as carelessly as the real one (strtoul)."""
import io, os, re, shutil, sys, tempfile, contextlib
import flash as F
SLOT = F.SLOT
def strtoul(s): # C's strtoul(s, NULL, 0)
    m = re.match(r"\s*([+-]?)(0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*)", s); v = 0
    if m: t = m[2]; v = int(t, 16) if t[:2].lower() == "0x" else int(t, 8) if t[0] == "0" else int(t)
    return (-v if m and m[1] == "-" else v) & 0xFFFFFFFF
class Fake:
    """fault: card, noinfo, short (list cut off), writefail, flip (one wrong byte), neighbour (writes slot 8 too), wrongslot, slot0empty,
    stray (every other list wrong at first: all empty, as on the real board on 2026-12-23), straylate (the same, but after writing), unsteady (never twice the same)"""
    def __init__(self, fault=None, held=None):
        self.fault, self.calls, self.mem = fault, [], bytearray(b"\xff" * (16 * SLOT))
        for i in range(9): self.put(i, "Core %d" % i)
        if fault == "slot0empty": self.mem[0:SLOT] = b"\xff" * SLOT
        if held: self.put(9, held)
        self.first = bytes(self.mem)
    def put(self, i, name):
        n = 300000 + i; info = n + 3; rom = info + 0x60; be = lambda v: v.to_bytes(4, "big")
        s = rom.to_bytes(3, "big") + bytes([i + 1]) * n + b"ch64" + be(1) + be(n) + be(3) + be(0) + be(rom) + name.encode().ljust(64, b"\0") + be(0x60) + be(info); self.mem[i * SLOT:i * SLOT + len(s)] = s
    def info(self):
        o = "sd card detected: %s\nSlot Core\nNr   Name\n" % ("yes" if self.fault == "card" else "no")
        for i in range(16 if self.fault != "short" else 12):
            b = self.mem[i * SLOT:(i + 1) * SLOT]; rom = int.from_bytes(b[:3], "big")
            if not 42 <= rom < SLOT: o += "%2d:  empty.\n" % i; continue
            info = int.from_bytes(b[rom - 4:rom], "big"); h = b[info:rom]; o += "%2d:  %-41s %06x %06x\n" % (i, h[24:88].split(b"\0")[0].decode(), 3, int.from_bytes(h[8:12], "big"))
        return o
    def run(self, *a, timeout=0):
        self.calls.append(a); k = sum(c[0] == "--info" for c in self.calls)
        if a[0] == "--info" and (self.fault == "stray" and k in (1, 3) or self.fault == "straylate" and k == 3): return 0, re.sub(r"(?m)^(\s*\d+:).*$", r"\1  empty.", self.info())
        if a[0] == "--info" and self.fault == "unsteady": return 0, self.info().replace("Core 5", "Core 5" + "x" * k)
        if a[0] == "--info": return (1, "error") if self.fault == "noinfo" else (0, self.info())
        if a[0] == "--flashrbf":
            if self.fault == "card": return 1, "error: please remove the sd card before flashing."
            n = strtoul(a[1]); img = F.image(a[2]); end = (len(img.rstrip(b"\xff")) + 0xFFFF) & ~0xFFFF
            if self.fault == "wrongslot": n = 0
            img = bytearray(img); r = int.from_bytes(img[:3], "big"); z = img.index(0, r - 72); img[z + 1:r - 8] = bytes((i * 37 + 1) & 255 for i in range(r - 9 - z)) # the rest of the name field: whatever was in memory
            self.mem[n * SLOT:n * SLOT + end] = img[:end]
            if self.fault == "flip": self.mem[n * SLOT + 4711] ^= 1
            if self.fault == "neighbour": self.mem[8 * SLOT:8 * SLOT + end] = img[:end]
            return (1 if self.fault == "writefail" else 0), "flashing core from '%s' (%d bytes to %08x.)...\n" % (a[2], 1, n << 20)
        if a[0] == "--readslot": n = strtoul(a[1]); open(a[2], "wb").write(self.mem[n * SLOT:(n + 1) * SLOT]); return 0, ""
        if a[0] == "--start": return 0, "core is valid: yes"
        raise AssertionError("a command that must never be used: %r" % (a,))
    def changed(self): return [i for i in range(16) if self.mem[i * SLOT:(i + 1) * SLOT] != self.first[i * SLOT:(i + 1) * SLOT]]
def go(tool, *argv):
    o = io.StringIO()
    with contextlib.redirect_stdout(o): rc = F.main(list(argv), tool, lambda: (lambda: None))
    return rc, o.getvalue()
def main():
    d = tempfile.mkdtemp(); F.HERE = d; F.RECORD = os.path.join(d, "results", "flash_record.json"); n = 0; os.makedirs(os.path.join(d, "results"))
    def ok(c, what):
        nonlocal n; n += 1
        if not c: print("FAILED:", what); sys.exit(1)
    good = os.path.join(d, "eslite_a1.rbf"); body = F.HEAD + bytes(i * 7 & 255 for i in range(410000)); open(good, "wb").write(body)
    try:
        # slots: everything but exactly "9" and "10" is refused, and the device is not even asked
        bad = [str(i) for i in range(-3, 40) if i not in (9, 10)] + ["", " ", "j", "J", "a", "A", "k", "nine", "09", "010", "011", "0x9", "0xA", "9 ", " 9", "9.", "9,10", "9-10", "+9", "-9", "9j", "10a", "9\n", "10\n", "\u0669", "99", "100", "--info", "all", "None", "4294967305"]
        for s in bad:
            for words in ("flash slot " + s, "flash slot 9", "flash slot 10"):
                t = Fake(); rc, o = go(t, "flash", s, good, "--ok", words); ok(rc and not t.calls and not t.changed(), "slot %r" % s)
            if s != "0": t = Fake(); rc, o = go(t, "start", s); ok(rc and not t.calls, "start %r" % s)
        # the confirmation for exactly this slot
        for w in (None, "", "yes", "flash slot 10", "flash slot 09", "Flash slot 9", "flash slot 9 "):
            t = Fake(); rc, o = go(t, "flash", "9", good, *(["--ok", w] if w is not None else [])); ok(rc and not t.calls, "words %r" % w)
        for a in (["flash"], ["flash", "9"], ["erase", "9"], ["--eraseslot", "9"], ["bootloader"], ["flash", good, "9", "--ok", "flash slot 9"], ["flash", "9", good, "--ok", "flash slot 9", "0"], ["--flashrbf", "0", good], []): t = Fake(); rc, o = go(t, *a); ok(rc and not t.calls, "options %r" % a)
        # files
        for name, data in (("other.rbf", body), ("eslite_a1.sof", body), ("eslite_" + "a" * 24 + ".rbf", body), ("eslite_A1.rbf", body), ("eslite_a1.b.rbf", body), ("eslite_small.rbf", body[:150000]), ("eslite_big.rbf", body * 3), ("eslite_head.rbf", b"\0" * 400000), ("eslite_rev.rbf", body.translate(F.REV)), ("eslite_empty.rbf", b"")):
            p = os.path.join(d, name); open(p, "wb").write(data); t = Fake(); rc, o = go(t, "flash", "9", p, "--ok", "flash slot 9"); ok(rc and not t.calls, "file " + name); ok(go(None, "check", p)[0] == 1, "check " + name)
        t = Fake(); ok(go(t, "flash", "9", os.path.join(d, "eslite_none.rbf"), "--ok", "flash slot 9")[0] == 1 and not t.calls, "missing file"); ok(go(None, "check", good)[0] == 0, "check of a good file")
        # the good way, for both slots; starting only after it
        for s in ("9", "10"):
            t = Fake(); ok(go(t, "start", s)[0] == 1 and not t.calls, "start before flashing"); rc, o = go(t, "flash", s, good, "--ok", "flash slot " + s); ok(rc == 0 and t.changed() == [int(s)], "good flash: " + o); ok([c[0] for c in t.calls] == ["--info"] * 2 + ["--flashrbf", "--readslot"] + ["--info"] * 2, "order of the commands")
            ok(F.wrong(bytes(t.mem[int(s) * SLOT:(int(s) + 1) * SLOT]), F.image(good)) == 0, "contents"); ok(go(t, "start", s)[0] == 0 and t.calls[-1] == ("--start", s), "start"); os.remove(F.RECORD)
        ok(go(Fake(), "start", "0")[0] == 0, "back to the C64"); t = Fake(held="eslite old"); ok(go(t, "flash", "9", good, "--ok", "flash slot 9")[0] == 0, "over an older ES-lite")
        t = Fake(held="Somebody else"); ok(go(t, "flash", "9", good, "--ok", "flash slot 9")[0] == 1 and not t.changed(), "another core in the slot"); t = Fake(held="eslitex"); ok(go(t, "flash", "9", good, "--ok", "flash slot 9")[0] == 1 and not t.changed(), "a similar name")
        # faults before writing: nothing changes. Faults while writing: noticed, and starting is refused, also after an earlier good flash
        for f in ("stray", "straylate"): t = Fake(f); rc, o = go(t, "flash", "9", good, "--ok", "flash slot 9"); ok(rc == 0 and t.changed() == [9], f + ": " + o)
        for f in ("card", "noinfo", "short", "slot0empty", "unsteady"): t = Fake(f); ok(go(t, "flash", "9", good, "--ok", "flash slot 9")[0] == 1 and not t.changed(), f)
        for f in ("writefail", "flip", "neighbour", "wrongslot"):
            ok(go(Fake(), "flash", "9", good, "--ok", "flash slot 9")[0] == 0, "good flash first"); t = Fake(f); rc, o = go(t, "flash", "9", good, "--ok", "flash slot 9"); ok(rc == 1, f + " is noticed: " + o); k = len(t.calls); ok(go(t, "start", "9")[0] == 1 and len(t.calls) == k, "no start after " + f)
        # every single byte of the slot counts, except those behind the end mark of the name; verify never writes, and only a right slot may be started
        t = Fake(); go(t, "flash", "9", good, "--ok", "flash slot 9"); raw = bytes(t.mem[9 * SLOT:10 * SLOT]); w = F.image(good); rom = int.from_bytes(w[:3], "big"); z = w.index(0, rom - 72); free = range(z + 1, rom - 8)
        ok(w[rom - 72:z] == b"eslite a1" and len(free) == 54 and F.wrong(raw, w) == 0, "the free bytes")
        def hurt(i): b = bytearray(w); b[i] ^= 0x10; return bytes(b)
        for i in [*range(0, 60), *range(60, rom - 96, 40009), *range(rom - 96, rom + 20), (rom + 0xFFFF & ~0xFFFF) - 1]: ok(F.wrong(hurt(i), w) == (0 if i in free else 1), "byte %x" % i)
        ok(F.wrong(b"", w) and F.wrong(w[:-1], w), "a short answer"); os.remove(F.RECORD); m = bytes(t.mem); k = len(t.calls); ok(go(t, "start", "9")[0] == 1 and go(t, "verify", "9", good)[0] == 0 and bytes(t.mem) == m and {c[0] for c in t.calls[k:]} == {"--readslot", "--info"} and go(t, "start", "9")[0] == 0, "verify")
        t.mem[9 * SLOT + 4711] ^= 1; ok(go(t, "verify", "9", good)[0] == 1 and go(t, "start", "9")[0] == 1, "verify of a wrong slot")
        for s in ("0", "1", "8", "j", "", "09"): t = Fake(); ok(go(t, "verify", s, good)[0] == 1 and not t.calls, "verify %r" % s)
        # the image: rebuilt from the slot backups of real cores
        b = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "chameleon-cores", "slot_backup_20261218"); real = 0
        for i in range(1, 9):
            p = os.path.join(b, "slot%d.bin" % i)
            if not os.path.exists(p): continue
            raw = open(p, "rb").read(); rom = int.from_bytes(raw[:3], "big"); h = raw[rom - 0x60:rom]; k = int.from_bytes(h[8:12], "big"); ok(raw[3:3 + k].translate(F.REV)[:len(F.HEAD)] == F.HEAD, "beginning of slot %d" % i)
            q = os.path.join(d, "eslite_x.rbf"); open(q, "wb").write(raw[3:3 + k].translate(F.REV)); mine = bytearray(F.image(q)); same = mine[:3 + k + 16] == raw[:3 + k + 16] and mine[3 + k + 20:3 + k + 24] == raw[3 + k + 20:3 + k + 24] and mine[3 + k + 0x58:3 + k + 0x60] == raw[3 + k + 0x58:3 + k + 0x60]; ok(same, "image of slot %d" % i); real += 1
        print("flash.py: %d checks passed; the slot format equals that of %d real cores" % (n, real))
    finally: shutil.rmtree(d)
main()
