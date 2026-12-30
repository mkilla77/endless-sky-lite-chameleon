"""Keeps the USB connection of the Turbo Chameleon 64 awake, without a window.

Windows puts the Chameleon's USB chip to sleep when no program has it open. A core started from the Chameleon's menu then waits, with nothing on the
screen, until something wakes the chip (gotcha 84, stage3-results.md 6.15). This program only holds the connection open. It has neither the right to
read nor to write, so it never sends anything: games, the C64 core, es.py, chacocmd and flashing are not touched.

  pythonw awake.pyw          start (a second start ends by itself); a shortcut in the Startup folder of Windows does it at every logon
  python  awake.pyw stop     end the running one
What it did: results\\awake.log. To remove it for good: delete the shortcut "Chameleon awake" from the Startup folder (Win+R, shell:startup).
"""
import ctypes, ctypes.wintypes as wt, os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); LOG = os.path.join(HERE, "results", "awake.log"); PAUSE = 2000  # ms; after power-on the chip stays awake for about 5 s

def say(text):
    try:
        if os.path.exists(LOG) and os.path.getsize(LOG) > 100000:
            with open(LOG, "rb") as f: rest = f.read()[-50000:]
            with open(LOG, "wb") as f: f.write(rest[rest.find(b"\n") + 1:])
        with open(LOG, "a", encoding="utf-8") as f: f.write(time.strftime("%Y-%m-%d %H:%M:%S ") + text + "\n")
    except OSError: pass  # the log is not worth an error

class Hold:
    """usb: find() -> paths, open(path) -> handle or None, alive(handle), close(handle)"""
    def __init__(self, usb, tell=say): self.usb, self.tell, self.h, self.path, self.last = usb, tell, None, None, None
    def note(self, text):
        if text != self.last: self.last = text; self.tell(text)
    def step(self):
        paths = self.usb.find()
        if self.h is not None and not (self.path in paths and self.usb.alive(self.h)): self.release(); self.note("the Chameleon is off or unplugged")
        if self.h is None and paths:
            self.h = self.usb.open(paths[0])
            if self.h is None: self.note("the Chameleon is there, but cannot be opened")
            else: self.path = paths[0]; self.note("the Chameleon is on: kept awake")
    def release(self):
        if self.h is not None: self.usb.close(self.h); self.h = None

class Usb:
    def __init__(self):
        sys.path.insert(0, HERE); import chamhid
        self.c = chamhid; self.find = chamhid.find_paths
    def open(self, path):
        h = self.c._k32.CreateFileW(path, 0, 3, None, 3, 0, None)  # no access rights, shared with everybody
        return None if h in (None, self.c.INVALID) else h
    def alive(self, h):
        a = self.c.HIDD_ATTRIBUTES(); a.Size = ctypes.sizeof(a); return bool(self.c._hid.HidD_GetAttributes(h, ctypes.byref(a)))  # Windows answers this itself
    def close(self, h): self.c._k32.CloseHandle(h)

def main(argv):
    k = ctypes.WinDLL("kernel32.dll", use_last_error=True)
    k.CreateEventW.argtypes = [ctypes.c_void_p, wt.BOOL, wt.BOOL, wt.LPCWSTR]; k.CreateEventW.restype = wt.HANDLE
    k.SetEvent.argtypes = [wt.HANDLE]; k.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
    stop = k.CreateEventW(None, True, False, "Local\\chameleon-awake-stop"); running = ctypes.get_last_error() == 183  # it exists already
    if argv[1:] == ["stop"]: running and k.SetEvent(stop); return 0
    if running: return 0
    say("started")
    try:
        hold = Hold(Usb())
        while True:
            hold.step()
            if k.WaitForSingleObject(stop, PAUSE) == 0: break
        hold.release(); say("ended"); return 0
    except Exception as e: say("STOPPED: %s: %s" % (type(e).__name__, e)); return 1
if __name__ == "__main__": sys.exit(main(sys.argv))
