"""Direct USB HID access to the Turbo Chameleon 64 from Python - stdlib only (ctypes + hid.dll).

No chacocmd process per call, no temp files: a memory read or write of up to 32 bytes is a
few USB round trips (~1-2 ms each) instead of ~50 ms per chacocmd run.

Frame (chacolib.c): byte 0 = command, byte 1 = control, bytes 2..33 = data. Windows HID adds
report-ID 0 in front, so a report is 35 bytes each way.

SAFETY: only the harmless commands are allowed - 0x00 status, 0xF0 version, 0x90 read memory,
0x92/0x93/0x9F write memory. Flash, FPGA reset, start core, bootloader and JTAG commands are
refused, and so is any memory address with bit 31 set (a write there resets the C64).
Don't use it while chacocmd/chcodenet or the Chaco GUI talk to the device.

Since 2026-12-09 (KB capabilities.md M-b, U1-U13):
- A lease (named mutex) lets only one chamhid user at a time talk to the device; a second one waits up to
  lease_ms and then gets ChameleonBusy. Nested `with Chameleon()` in one thread is fine.
- read()/write() keep DEPTH = 4 frames in flight: 31 KB/s instead of 15.6. depth=1 gives the old behaviour.
- progress(done, total) callbacks; returning False stops the transfer between frames (ChameleonAborted).
- Typed errors (all ChameleonError): ChameleonTimeout, ChameleonGone (+ reopen()), ChameleonBusy.
- write() always sends the closing 0x9F, also after an error; late replies of a failed call are drained.
- begin() waits out the D3-wake stray report (tagged $00) right after opening.

    from chamhid import Chameleon
    with Chameleon() as ch:
        ch.read(0x0400, 40)          # bytes
        ch.write(0xC000, b"\\x01\\x02")

Run as a script for a self-test / timing report: python -I chamhid.py
"""
import collections, ctypes, ctypes.wintypes as wt, time

VID, PID = 0x18D8, 0x201D
ALLOWED = {0x00, 0xF0, 0x90, 0x92, 0x93, 0x9F}
# Byte 0 of each reply (VERIFIED 2026-12-05): the command itself, except $80 for a memory read.
REPLY_TAG = {0x00: 0x00, 0xF0: 0xF0, 0x90: 0x80, 0x92: 0x92, 0x93: 0x93, 0x9F: 0x9F}

_hid = ctypes.WinDLL("hid.dll")
_setup = ctypes.WinDLL("setupapi.dll", use_last_error=True)
_k32 = ctypes.WinDLL("kernel32.dll", use_last_error=True)

class GUID(ctypes.Structure):
    _fields_ = [("Data1", wt.DWORD), ("Data2", wt.WORD), ("Data3", wt.WORD), ("Data4", ctypes.c_ubyte * 8)]

class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
    _fields_ = [("cbSize", wt.DWORD), ("InterfaceClassGuid", GUID), ("Flags", wt.DWORD), ("Reserved", ctypes.c_void_p)]

class HIDD_ATTRIBUTES(ctypes.Structure):
    _fields_ = [("Size", wt.ULONG), ("VendorID", wt.USHORT), ("ProductID", wt.USHORT), ("VersionNumber", wt.USHORT)]

class HIDP_CAPS(ctypes.Structure):
    _fields_ = [("Usage", wt.USHORT), ("UsagePage", wt.USHORT), ("InputReportByteLength", wt.USHORT),
                ("OutputReportByteLength", wt.USHORT), ("FeatureReportByteLength", wt.USHORT),
                ("Reserved", wt.USHORT * 17), ("NumberLinkCollectionNodes", wt.USHORT),
                ("NumberInputButtonCaps", wt.USHORT), ("NumberInputValueCaps", wt.USHORT),
                ("NumberInputDataIndices", wt.USHORT), ("NumberOutputButtonCaps", wt.USHORT),
                ("NumberOutputValueCaps", wt.USHORT), ("NumberOutputDataIndices", wt.USHORT),
                ("NumberFeatureButtonCaps", wt.USHORT), ("NumberFeatureValueCaps", wt.USHORT),
                ("NumberFeatureDataIndices", wt.USHORT)]

class OVERLAPPED(ctypes.Structure):
    _fields_ = [("Internal", ctypes.c_void_p), ("InternalHigh", ctypes.c_void_p),
                ("Offset", wt.DWORD), ("OffsetHigh", wt.DWORD), ("hEvent", wt.HANDLE)]

_hid.HidD_GetHidGuid.argtypes = [ctypes.POINTER(GUID)]
_hid.HidD_GetAttributes.argtypes = [wt.HANDLE, ctypes.POINTER(HIDD_ATTRIBUTES)]
_hid.HidD_GetPreparsedData.argtypes = [wt.HANDLE, ctypes.POINTER(ctypes.c_void_p)]
_hid.HidD_FreePreparsedData.argtypes = [ctypes.c_void_p]
_hid.HidP_GetCaps.argtypes = [ctypes.c_void_p, ctypes.POINTER(HIDP_CAPS)]
_hid.HidP_GetCaps.restype = ctypes.c_long
_hid.HidD_FlushQueue.argtypes = [wt.HANDLE]
_hid.HidD_GetNumInputBuffers.argtypes = [wt.HANDLE, ctypes.POINTER(wt.ULONG)]
_setup.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), wt.LPCWSTR, wt.HWND, wt.DWORD]
_setup.SetupDiGetClassDevsW.restype = ctypes.c_void_p
_setup.SetupDiEnumDeviceInterfaces.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(GUID), wt.DWORD,
                                               ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)]
_setup.SetupDiGetDeviceInterfaceDetailW.argtypes = [ctypes.c_void_p, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA),
                                                    ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
_setup.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
_k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE]
_k32.CreateFileW.restype = wt.HANDLE
_k32.CreateEventW.argtypes = [ctypes.c_void_p, wt.BOOL, wt.BOOL, wt.LPCWSTR]
_k32.CreateEventW.restype = wt.HANDLE
_k32.ReadFile.argtypes = [wt.HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.c_void_p, ctypes.POINTER(OVERLAPPED)]
_k32.WriteFile.argtypes = [wt.HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.c_void_p, ctypes.POINTER(OVERLAPPED)]
_k32.GetOverlappedResult.argtypes = [wt.HANDLE, ctypes.POINTER(OVERLAPPED), ctypes.POINTER(wt.DWORD), wt.BOOL]
_k32.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
_k32.CancelIo.argtypes = [wt.HANDLE]
_k32.ResetEvent.argtypes = [wt.HANDLE]
_k32.CloseHandle.argtypes = [wt.HANDLE]

_k32.CreateMutexW.argtypes = [ctypes.c_void_p, wt.BOOL, wt.LPCWSTR]
_k32.CreateMutexW.restype = wt.HANDLE
_k32.ReleaseMutex.argtypes = [wt.HANDLE]

INVALID = ctypes.c_void_p(-1).value
ERROR_IO_PENDING = 997
ERROR_DEVICE_NOT_CONNECTED, ERROR_GEN_FAILURE, ERROR_FILE_NOT_FOUND = 1167, 31, 2
WAIT_OBJECT_0, WAIT_ABANDONED, WAIT_TIMEOUT = 0, 0x80, 0x102
LEASE_NAME = "Local\\chamhid-18d8-201d"     # one chamhid user at a time (per Windows session)
STRAY_WINDOW = 0.06                         # the D3-wake stray report comes 30-40 ms after opening (usb_protocol §9)

class ChameleonError(Exception):
    pass

class ChameleonTimeout(ChameleonError):
    """The device did not answer in time (it may still be busy or the cable is loose)."""

class ChameleonGone(ChameleonError):
    """The device disappeared (unplugged or powered off). Chameleon.reopen() tries again."""

class ChameleonBusy(ChameleonError):
    """Another chamhid user holds the lease."""

class ChameleonAborted(ChameleonError):
    """A progress callback returned False: the transfer stopped between two 32-byte frames."""

def find_paths():
    """Device paths of all HID interfaces with the Chameleon's VID/PID."""
    guid = GUID(); _hid.HidD_GetHidGuid(ctypes.byref(guid))
    hdev = _setup.SetupDiGetClassDevsW(ctypes.byref(guid), None, None, 0x12)   # PRESENT | DEVICEINTERFACE
    if hdev in (None, INVALID):
        raise ChameleonError("SetupDiGetClassDevs failed")
    paths = []
    try:
        i = 0
        while True:
            ifd = SP_DEVICE_INTERFACE_DATA(); ifd.cbSize = ctypes.sizeof(ifd)
            if not _setup.SetupDiEnumDeviceInterfaces(hdev, None, ctypes.byref(guid), i, ctypes.byref(ifd)):
                break
            i += 1
            need = wt.DWORD()
            _setup.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(ifd), None, 0, ctypes.byref(need), None)
            buf = ctypes.create_string_buffer(need.value)
            ctypes.cast(buf, ctypes.POINTER(wt.DWORD))[0] = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6
            if not _setup.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(ifd), buf, need, None, None):
                continue
            path = ctypes.wstring_at(ctypes.addressof(buf) + 4)
            if ("vid_%04x&pid_%04x" % (VID, PID)) in path.lower():
                paths.append(path)
    finally:
        _setup.SetupDiDestroyDeviceInfoList(hdev)
    return paths

class Chameleon:
    """One open Chameleon. `lease_ms`: how long to wait for another chamhid user to finish (0 = fail at once).
    The lease is a named mutex, so it is recursive inside one thread: nested `with Chameleon()` blocks in one
    script still work."""
    DEPTH = 4                   # frames in flight for read()/write(); 1 = the old one-at-a-time behaviour

    def __init__(self, path=None, lease_ms=3000):
        self.h = None
        self.lease = _k32.CreateMutexW(None, False, LEASE_NAME)
        if not self.lease:
            raise ChameleonError("CreateMutex failed (error %d)" % ctypes.get_last_error())
        w = _k32.WaitForSingleObject(self.lease, lease_ms)
        if w not in (WAIT_OBJECT_0, WAIT_ABANDONED):
            _k32.CloseHandle(self.lease); self.lease = None
            raise ChameleonBusy("another chamhid user holds the Chameleon (waited %d ms)" % lease_ms)
        try:
            self._open(path)
        except Exception:
            self._release(); raise
        self.discarded = collections.deque(maxlen=100)   # stray reports skipped by xfer() (wrong tag)

    def _open(self, path=None):
        paths = [path] if path else find_paths()
        if not paths:
            raise ChameleonGone("Chameleon (USB %04x:%04x) not found" % (VID, PID))
        self.path = paths[0]
        self.h = _k32.CreateFileW(self.path, 0xC0000000, 3, None, 3, 0x40000000, None)  # R/W, share R/W, OPEN_EXISTING, OVERLAPPED
        if self.h in (None, INVALID):
            self.h = None
            raise ChameleonError("cannot open %s (error %d)" % (self.path, ctypes.get_last_error()))
        self.opened = time.perf_counter()
        self.ev = _k32.CreateEventW(None, True, False, None)
        attr = HIDD_ATTRIBUTES(); attr.Size = ctypes.sizeof(attr)
        _hid.HidD_GetAttributes(self.h, ctypes.byref(attr))
        self.attributes = attr
        pp = ctypes.c_void_p(); caps = HIDP_CAPS()
        if not _hid.HidD_GetPreparsedData(self.h, ctypes.byref(pp)):
            raise ChameleonError("HidD_GetPreparsedData failed")
        try:
            if _hid.HidP_GetCaps(pp, ctypes.byref(caps)) != 0x00110000:
                raise ChameleonError("HidP_GetCaps failed")
        finally:
            _hid.HidD_FreePreparsedData(pp)
        self.caps = caps
        self.inlen, self.outlen = caps.InputReportByteLength, caps.OutputReportByteLength
        n = wt.ULONG(); _hid.HidD_GetNumInputBuffers(self.h, ctypes.byref(n))
        self.num_input_buffers = n.value

    def _close_handle(self):
        if self.h:
            _k32.CloseHandle(self.ev); _k32.CloseHandle(self.h); self.h = None

    def _release(self):
        if self.lease:
            _k32.ReleaseMutex(self.lease); _k32.CloseHandle(self.lease); self.lease = None

    def close(self):
        self._close_handle(); self._release()

    def reopen(self, tries=10, wait_s=0.5):
        """Open the device again (keeps the lease), e.g. after ChameleonGone. Raises ChameleonGone if it stays away."""
        self._close_handle()
        for _ in range(tries):
            try:
                self._open(); return
            except ChameleonError:
                time.sleep(wait_s)
        raise ChameleonGone("Chameleon did not come back")

    def __enter__(self): return self
    def __exit__(self, *a): self.close()

    # --- raw reports -------------------------------------------------------------------------
    def _io(self, fn, buf, n, timeout_ms):
        if not self.h:
            raise ChameleonError("device is closed")
        ov = OVERLAPPED(); ov.hEvent = self.ev
        _k32.ResetEvent(self.ev)
        got = wt.DWORD()
        if not fn(self.h, buf, n, None, ctypes.byref(ov)):
            err = ctypes.get_last_error()
            if err in (ERROR_DEVICE_NOT_CONNECTED, ERROR_GEN_FAILURE, ERROR_FILE_NOT_FOUND):
                raise ChameleonGone("device gone (error %d)" % err)
            if err != ERROR_IO_PENDING:
                raise ChameleonError("I/O error %d" % err)
            if _k32.WaitForSingleObject(self.ev, timeout_ms) != WAIT_OBJECT_0:
                _k32.CancelIo(self.h)
                _k32.GetOverlappedResult(self.h, ctypes.byref(ov), ctypes.byref(got), True)
                return None
        if not _k32.GetOverlappedResult(self.h, ctypes.byref(ov), ctypes.byref(got), True):
            err = ctypes.get_last_error()
            if err in (ERROR_DEVICE_NOT_CONNECTED, ERROR_GEN_FAILURE, ERROR_FILE_NOT_FOUND):
                raise ChameleonGone("device gone (error %d)" % err)
            return None
        return got.value

    def send(self, frame, timeout_ms=1000):
        """Send one 34-byte frame (report-ID 0 is added)."""
        buf = ctypes.create_string_buffer(b"\x00" + bytes(frame).ljust(self.outlen - 1, b"\x00"), self.outlen)
        if self._io(_k32.WriteFile, buf, self.outlen, timeout_ms) is None:
            raise ChameleonTimeout("write timeout")

    def recv(self, timeout_ms=1000):
        """One input report without its report-ID byte (34 bytes), or None on timeout."""
        buf = ctypes.create_string_buffer(self.inlen)
        n = self._io(_k32.ReadFile, buf, self.inlen, timeout_ms)
        if n is None:
            return None
        return buf.raw[1:n]

    def flush(self):
        """Throw away input reports Windows has queued for this handle."""
        _hid.HidD_FlushQueue(self.h)

    def drain(self, timeout_ms=5):
        """Read and return every input report that is already waiting."""
        out = []
        while True:
            r = self.recv(timeout_ms)
            if r is None:
                return out
            out.append(r)

    def _settle(self, ms=50):
        """After a failed call: collect late replies still on their way, so they can't answer the next call."""
        try:
            self.discarded.extend(self.drain(ms))
        except ChameleonError:
            pass

    def _recv_tag(self, want, timeout_ms, what):
        deadline = time.perf_counter() + timeout_ms / 1000.0
        while True:
            left = int((deadline - time.perf_counter()) * 1000)
            r = self.recv(max(left, 1)) if left > 0 else None
            if r is None:
                raise ChameleonTimeout("no reply to %s" % what)
            if r[0] == want:
                return r
            self.discarded.append(r)

    def xfer(self, cmd, ctrl=0, data=b"", timeout_ms=2000):
        """Send one command and return its 34-byte reply.

        Replies are tagged in byte 0 (the command, or $80 for a memory read), so a stray
        report with another tag is skipped and kept in self.discarded."""
        if cmd not in ALLOWED:
            raise ChameleonError("command %02x not allowed by chamhid" % cmd)
        self.send(bytes([cmd, ctrl]) + bytes(data)[:32])
        return self._recv_tag(REPLY_TAG[cmd], timeout_ms, "command %02x" % cmd)

    def begin(self):
        """Start a transaction clean: drop anything Windows has queued for this handle. Right after opening,
        wait out the window in which the D3-wake stray report ($00 tag) can still arrive."""
        left = STRAY_WINDOW - (time.perf_counter() - self.opened)
        if left > 0:
            time.sleep(left)
        self.flush()

    # --- commands ----------------------------------------------------------------------------
    def version(self):
        """(firmware version, SD flag) from command 0xF0."""
        self.begin()
        r = self.xfer(0xF0)
        return r[3], r[2]

    def status(self):
        self.begin()                    # the stray is tagged $00 like this reply: begin() waits it out
        return self.xfer(0x00)[2:5]

    @staticmethod
    def _addr(a):
        if a < 0 or a >= 0x80000000:
            raise ChameleonError("address %x refused (bit 31 = remote reset)" % a)
        return bytes([a & 0xff, (a >> 8) & 0xff, (a >> 16) & 0xff, (a >> 24) & 0xff])

    def read(self, addr, n, progress=None, depth=None):
        """Read n bytes. Up to `depth` (default DEPTH) requests are in flight; replies come back in order
        (VERIFIED up to 32, capabilities.md A10). progress(done, total) is called after each frame; if it
        returns False the read stops with ChameleonAborted."""
        depth = max(1, min(32, depth or self.DEPTH))
        if n <= 0:
            return b""
        self._addr(addr + n - 1)
        self.begin()
        offs = list(range(0, n, 32))
        out, sent, got = bytearray(), 0, 0
        try:
            while got < len(offs):
                while sent < len(offs) and sent - got < depth:
                    self.send(bytes([0x90, 0]) + self._addr(addr + offs[sent])); sent += 1
                r = self._recv_tag(0x80, 4000, "memory read at %x" % (addr + offs[got]))
                out += r[2:2 + min(32, n - offs[got])]; got += 1
                if progress is not None and progress(len(out), n) is False:
                    raise ChameleonAborted("read aborted after %d of %d bytes" % (len(out), n))
        except BaseException:
            if sent > got:
                self._settle()
            raise
        return bytes(out)

    def write(self, addr, data, progress=None, depth=None):
        """Write data. After the 0x92 address frame, up to `depth` 0x93 frames are in flight (VERIFIED up to 32,
        capabilities.md A14). The closing 0x9F is always sent, even after an error or an abort; on abort the
        frames sent so far are written. progress(done, total) as in read()."""
        data = bytes(data)
        depth = max(1, min(32, depth or self.DEPTH))
        self._addr(addr); self._addr(addr + max(len(data) - 1, 0))
        self.begin()
        self.xfer(0x92, 0, self._addr(addr))
        chunks = [data[i:i + 32] for i in range(0, len(data), 32)]
        sent = got = 0
        ok = False
        try:
            while got < len(chunks):
                while sent < len(chunks) and sent - got < depth:
                    self.send(bytes([0x93, len(chunks[sent])]) + chunks[sent]); sent += 1
                self._recv_tag(0x93, 2000, "write frame %d" % got); got += 1
                if progress is not None and progress(min(got * 32, len(data)), len(data)) is False:
                    raise ChameleonAborted("write aborted after %d of %d bytes" % (min(got * 32, len(data)), len(data)))
            ok = True
        finally:
            if not ok:
                if sent > got:
                    self._settle()
                try:
                    self.xfer(0x9F)          # close the transaction even after an error
                except ChameleonError:
                    pass
        self.xfer(0x9F)

def _selftest():
    with Chameleon() as ch:
        a = ch.attributes
        print("path      %s" % ch.path)
        print("VID/PID   %04x:%04x  version %04x" % (a.VendorID, a.ProductID, a.VersionNumber))
        print("caps      input %d, output %d, feature %d bytes; usage page %04x usage %04x; %d input buffers"
              % (ch.inlen, ch.outlen, ch.caps.FeatureReportByteLength, ch.caps.UsagePage, ch.caps.Usage,
                 ch.num_input_buffers))
        print("queued before any command: %d report(s)" % len(ch.drain(20)))
        fw, sd = ch.version()
        print("firmware  %02x, SD flag %d" % (fw, sd))
        t = time.perf_counter(); n = 100
        for _ in range(n): ch.read(0x0400, 32)
        print("read 32 bytes:   %.2f ms per call" % ((time.perf_counter() - t) * 1000 / n))
        t = time.perf_counter()
        for _ in range(10): ch.read(0x0400, 1000)
        print("read 1000 bytes: %.2f ms per call" % ((time.perf_counter() - t) * 1000 / 10))

if __name__ == "__main__":
    _selftest()
