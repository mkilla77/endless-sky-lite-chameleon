#!/usr/bin/env python3
"""Guard for flashing the ES-lite core: the only way this project writes to the Chameleon's flash chip.

  flash.py check FILE.rbf                         looks at the file only. No device.
  flash.py list                                   the core list (STOPS the running core: the C64 resets)
  flash.py flash SLOT FILE.rbf --ok "flash slot SLOT"   slot 9 or 10 only
  flash.py verify SLOT FILE.rbf                   reads slot 9 or 10 again and compares it with the file. Writes nothing
  flash.py start SLOT                             9 or 10 (only what was flashed and read back correctly here), or 0 = back to the C64

Why: chacocmd reads the slot with strtoul, so "j", an empty text or "09" all mean slot 0, the user's main C64 core, and it asks nothing.
Rules here: the slot must be exactly "9" or "10"; the words after --ok must be typed for this slot; the card must be out; the slot must be empty or hold
an ES-lite core; after flashing the slot is read back and compared byte by byte, and all other entries of the core list must be unchanged.
Every flash needs the user's own yes first: --ok is where it is written down, not a replacement for it."""
import hashlib, json, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); CHACOCMD = os.environ.get("CHACOCMD", "chacocmd.exe"); SLOT = 1 << 20
MAY_FLASH = {"9": 9, "10": 10}; MAY_START = {"0": 0, "9": 9, "10": 10}; NAME = re.compile(r"eslite_[a-z0-9_]{1,23}\.rbf")
RECORD = os.path.join(HERE, "results", "flash_record.json")
HEAD = b"\xff" * 32 + b"\x6a\xf7\xf7\xf7\xf7\xf7"   # the beginning of every working core's file for this chip

class No(Exception): pass

class Tool: # chacocmd, one command per call. No shell, no free text.
    def run(self, *args, timeout=600):
        try: p = subprocess.run([CHACOCMD, "--verbose", "--noprogress", *args], capture_output=True, text=True, errors="replace", timeout=timeout)
        except subprocess.TimeoutExpired: raise No("chacocmd did not end within %d s: %s" % (timeout, " ".join(args)))
        return p.returncode, p.stdout + p.stderr

def lease(): # the lock of chamhid.py (no other session of this PC may talk to the board meanwhile), and the USB connection kept open for the whole job:
    # Windows lets the device sleep when nobody has it open, and on waking it can send a report nobody asked for. chacocmd takes that for the first
    # answer and is one answer behind from then on (2026-12-23: the whole core list "empty"; gotcha 1). begin() waits until such a report is over.
    sys.path.insert(0, HERE); import chamhid
    try: c = chamhid.Chameleon(lease_ms=3000)
    except chamhid.ChameleonError as e: raise No("the Chameleon cannot be used: %s" % e)
    try: c.begin()
    except chamhid.ChameleonError as e: c.close(); raise No("the Chameleon does not answer: %s" % e)
    return c.close

def rbf(path):
    n = os.path.basename(path)
    if not NAME.fullmatch(n): raise No("the file name must be eslite_<small letters, digits, _>.rbf, at most 30 characters (it becomes the name in the core list): " + repr(n))
    d = open(path, "rb").read()
    if not 200000 < len(d) <= SLOT - 0x100: raise No("wrong size for this chip: %d bytes" % len(d))
    if d[:len(HEAD)] != HEAD: raise No("this is not a configuration file for this chip (first bytes %s)" % d[:40].hex())
    return d
def corename(path): return os.path.basename(path)[:-4].replace("_", " ")
REV = bytes(int("{:08b}".format(i)[::-1], 2) for i in range(256))
def image(path): # what chameleon_prepareslot of chacolib.c makes of the file: the whole slot, with FF behind it
    d = rbf(path); n = len(d); be = lambda v: v.to_bytes(4, "big"); info = 3 + n; rom = info + 0x60
    s = rom.to_bytes(3, "big") + d.translate(REV) + b"ch64" + be(1) + be(n) + be(3) + be(0) + be(rom) + corename(path).encode().ljust(64, b"\0") + be(0x60) + be(info)
    assert len(s) == rom; return s + b"\xff" * (SLOT - len(s))

def wrong(got, want): # how many bytes of the slot differ from the image, up to the end of its last 64 KB block (only whole blocks are erased and written)
    # chacocmd leaves whatever was in its memory behind the end mark (0) of the name, as in all 8 cores of the backup: these bytes do not count
    if len(got) != SLOT: return SLOT
    rom = int.from_bytes(want[:3], "big"); name = rom - 0x60 + 24; stop = want.index(0, name, name + 64); end = (rom + 0xFFFF) & ~0xFFFF
    return sum(x != y for i, (x, y) in enumerate(zip(got[:end], want)) if not stop < i < name + 64)
def readback(tool, n):
    back = os.path.join(HERE, "results", "slot%d_readback.bin" % n); os.makedirs(os.path.dirname(back), exist_ok=True)
    if os.path.exists(back): os.remove(back)
    print("reading slot %d back ..." % n, flush=True); rc, out = tool.run("--readslot", str(n), back); return open(back, "rb").read() if not rc and os.path.exists(back) else b""
def note(record, n, path): record[str(n)] = dict(file=os.path.basename(path), sha256=hashlib.sha256(open(path, "rb").read()).hexdigest(), time=time.strftime("%Y-%m-%d %H:%M:%S")); save(record)
def verify(tool, slot, path):
    n = MAY_FLASH[slot]; want = image(path); record = json.load(open(RECORD)) if os.path.exists(RECORD) else {}; record.pop(str(n), None); save(record)
    bad = wrong(readback(tool, n), want); l, _ = cores(tool); show(l)
    if bad: raise No("slot %d is wrong in %d bytes. Do not start it." % (n, bad))
    if not l[n].startswith(corename(path) + " "): raise No("the list shows another name in slot %d: %s" % (n, l[n]))
    note(record, n, path); print("slot %d holds exactly %s." % (n, os.path.basename(path)))

def readlist(tool): # {slot: line} for all 16 slots, and whether an SD card is in
    rc, out = tool.run("--info")
    if rc: raise No("chacocmd --info failed:\n" + out)
    l = {int(m[1]): m[2].strip() for m in re.finditer(r"^\s*(\d+):\s+(.*)$", out, re.M)}; card = re.search(r"sd card detected: (yes|no)", out)
    if sorted(l) != list(range(16)) or not card: raise No("the core list is incomplete:\n" + out)
    return l, card[1] == "yes"
def cores(tool): # only a list that was read twice in a row in the same way counts
    old = None
    for _ in range(5):
        new = readlist(tool)
        if new == old: return new
        old = new
    raise No("the core list is different each time it is read")
def show(l):
    for i in range(16): print("%2d  %s" % (i, l[i][:42].strip()))

def flash(tool, slot, path, ok):
    if slot not in MAY_FLASH: raise No("slot %r is not allowed. Only 9 and 10." % (slot,))
    n = MAY_FLASH[slot]; want = image(path)
    if ok != "flash slot %d" % n: raise No('missing: --ok "flash slot %d", after the user has agreed to it' % n)
    record = json.load(open(RECORD)) if os.path.exists(RECORD) else {}
    before, card = cores(tool); show(before)
    if card: raise No("an SD card is in the Chameleon. Take it out first.")
    if before[0] == "empty.": raise No("slot 0 is reported empty: the list cannot be right. Nothing was written.")
    if not (before[n] == "empty." or before[n].startswith("eslite ")): raise No("slot %d holds another core: %s. Nothing was written." % (n, before[n][:42].strip()))
    record.pop(str(n), None); save(record)
    print("writing %s (%d bytes) to slot %d ..." % (os.path.basename(path), os.path.getsize(path), n), flush=True); assert n in (9, 10)
    rc, out = tool.run("--flashrbf", str(n), os.path.abspath(path))
    if rc: raise No("chacocmd reports an error while writing slot %d. Do not start it.\n%s" % (n, out))
    if "to %08x" % (n << 20) not in out: raise No("chacocmd names another address than slot %d. STOP, look at this:\n%s" % (n, out))
    bad = wrong(readback(tool, n), want)
    after, _ = cores(tool); changed = [i for i in range(16) if i != n and before[i] != after[i]]; show(after)
    if changed: raise No("OTHER SLOTS CHANGED: %s. Do nothing more, tell the user." % changed)
    if bad: raise No("slot %d is wrong in %d bytes. Do not start it; flash it again." % (n, bad))
    if not after[n].startswith(corename(path) + " "): raise No("the list shows another name in slot %d: %s" % (n, after[n]))
    note(record, n, path); print("slot %d is right: every byte compared, all other entries of the list unchanged." % n)
def save(r): os.makedirs(os.path.dirname(RECORD), exist_ok=True); json.dump(r, open(RECORD, "w"), indent=1)

def start(tool, slot):
    if slot not in MAY_START: raise No("slot %r is not allowed here. Only 9 and 10, and 0 for the way back." % (slot,))
    n = MAY_START[slot]
    if n and str(n) not in (json.load(open(RECORD)) if os.path.exists(RECORD) else {}): raise No("slot %d was not flashed and read back correctly by this script" % n)
    rc, out = tool.run("--start", str(n), timeout=60); print(out.strip())
    if rc: raise No("chacocmd reports an error")

def main(argv, tool=None, lock=lease):
    try:
        if len(argv) == 2 and argv[0] == "check":
            d = rbf(argv[1]); image(argv[1]); print("%s: %d bytes, name in the list: '%s', sha256 %s" % (os.path.basename(argv[1]), len(d), corename(argv[1]), hashlib.sha256(d).hexdigest())); return 0
        job = None
        if argv == ["list"]: job = lambda t: show(cores(t)[0])
        elif len(argv) == 5 and argv[0] == "flash" and argv[3] == "--ok": job = lambda t: flash(t, argv[1], argv[2], argv[4])
        elif len(argv) == 3 and argv[0] == "flash": job = lambda t: flash(t, argv[1], argv[2], None)
        elif len(argv) == 3 and argv[0] == "verify": job = lambda t: verify(t, argv[1], argv[2])
        elif len(argv) == 2 and argv[0] == "start": job = lambda t: start(t, argv[1])
        if not job: print(__doc__); return 2
        # everything that can be refused without the device is refused before it is touched
        if argv[0] == "flash":
            if argv[1] not in MAY_FLASH: raise No("slot %r is not allowed. Only 9 and 10." % argv[1])
            image(argv[2])
            if len(argv) < 5 or argv[4] != "flash slot " + argv[1]: raise No('missing: --ok "flash slot %s", after the user has agreed to it' % argv[1])
        if argv[0] == "verify":
            if argv[1] not in MAY_FLASH: raise No("slot %r is not allowed. Only 9 and 10." % argv[1])
            image(argv[2])
        if argv[0] == "start" and argv[1] not in MAY_START: raise No("slot %r is not allowed here. Only 9 and 10, and 0 for the way back." % argv[1])
        free = lock()
        try: job(tool or Tool())
        finally: free()
        return 0
    except (No, OSError) as e: print("REFUSED / STOPPED:", e); return 1
if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
