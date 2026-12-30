"""The SD card (or any folder): what is on it, which files differ, copying. Only ordinary files are written, never the drive itself."""
import ctypes, hashlib, mmap, os, shutil
from .project import PROJECT, Problem, Stopped, megabytes, sha256
from .release import version_in

KINDS = {2: "removable drive", 3: "fixed disk", 4: "network drive", 5: "CD drive", 6: "RAM disk"}


class Drive:
    """The drive a folder lies on, for the question before copying."""
    def __init__(self, folder):
        self.root = os.path.splitdrive(os.path.abspath(folder))[0] + "\\"
        k = ctypes.windll.kernel32
        name, system = ctypes.create_unicode_buffer(261), ctypes.create_unicode_buffer(261)
        serial = ctypes.c_uint32()
        if not k.GetVolumeInformationW(ctypes.c_wchar_p(self.root), name, 261, ctypes.byref(serial), None, None, system, 261):
            raise Problem("Drive %s does not answer. Is the card in the reader?" % self.root[:2])
        self.name, self.system, self.serial = name.value or "(no name)", system.value, serial.value
        self.kind_number = k.GetDriveTypeW(ctypes.c_wchar_p(self.root))
        self.kind = KINDS.get(self.kind_number, "drive")
        u = shutil.disk_usage(self.root)
        self.total, self.free = u.total, u.free
        self.is_root = os.path.normcase(os.path.abspath(folder)) == os.path.normcase(self.root)

    def __str__(self):
        return "%s  \"%s\", %s, %s, %s, %s free" % (self.root[:2], self.name, megabytes(self.total), self.kind, self.system, megabytes(self.free))


def removable():
    """The roots of all removable drives with a card in them."""
    k, out = ctypes.windll.kernel32, []
    mask = k.GetLogicalDrives()
    for i in range(26):
        root = chr(65 + i) + ":\\"
        if mask >> i & 1 and k.GetDriveTypeW(ctypes.c_wchar_p(root)) == 2 and os.path.isdir(root):
            out.append(root)
    return out


def check_target(folder):
    if not folder or not os.path.isdir(folder):
        raise Problem("Please choose the SD card or a folder first.")
    f = os.path.normcase(os.path.abspath(folder))
    if (f + os.sep).startswith(os.path.normcase(PROJECT) + os.sep):
        raise Problem("Please choose a folder outside the project %s." % PROJECT)
    if os.path.isdir(os.path.join(folder, "data")) and os.path.isdir(os.path.join(folder, "images")):
        raise Problem("This folder holds an installed Endless Sky. Please choose the SD card or another folder.")


def version(folder):
    """The Endless Sky version of the files on the card: (version, details of the updater's VERSION.TXT); (None, {}) without ES-lite."""
    e = os.path.join(folder, "ESLITE")
    if not os.path.isfile(os.path.join(e, "GAME.GAM")):
        return None, {}
    details = {}
    try:
        with open(os.path.join(e, "VERSION.TXT"), encoding="utf-8", errors="replace") as f:
            details = dict((x.strip() for x in l.split(":", 1)) for l in f if ":" in l)
    except OSError:
        pass
    if details.get("Endless Sky"):
        return details["Endless Sky"], details
    try:
        with open(os.path.join(e, "CREDITS.TXT"), encoding="utf-8", errors="replace") as f:
            return version_in(f.read()) or "unknown", details
    except OSError:
        return "unknown", details


def files(folder):
    return sorted(os.path.relpath(os.path.join(d, n), folder) for d, _, names in os.walk(folder) for n in names)


def compare(new, target, stop=lambda: False, progress=lambda done, total: None):
    """[(name, size, "new" | "changed")] of all files that have to be copied; only equal checksums count as equal."""
    out, todo = [], files(new)
    total, done = sum(os.path.getsize(os.path.join(new, n)) for n in todo) * 2 or 1, [0]

    def more(n):
        done[0] += n
        progress(min(done[0], total), total)
    for n in todo:
        a, b = os.path.join(new, n), os.path.join(target, n)
        size = os.path.getsize(a)
        if not os.path.exists(b):
            out.append((n, size, "new"))
        elif not os.path.isfile(b):
            raise Problem("On the card, %s is a folder. Please rename it and try again." % n)
        elif os.path.getsize(b) != size or sha256(a, stop, more) != sha256(b, stop, more):
            out.append((n, size, "changed"))
    return out


def read_back(path, stop=lambda: False, progress=lambda n: None):
    """The checksum of what is really on the card: read without Windows' cache."""
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.CreateFileW.restype, k.CreateFileW.argtypes = ctypes.c_void_p, [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    k.ReadFile.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]
    k.CloseHandle.argtypes = [ctypes.c_void_p]
    h = k.CreateFileW(path, 0x80000000, 1, None, 3, 0x20000000 | 0x08000000, None)  # read, share reading, existing file, no buffering, in order
    if h in (None, ctypes.c_void_p(-1).value):
        return sha256(path, stop, progress)
    block, got, s = mmap.mmap(-1, 1 << 20), ctypes.c_uint32(), hashlib.sha256()    # mmap: memory that starts on a page, as this way of reading needs it
    address = ctypes.addressof(ctypes.c_char.from_buffer(block))
    try:
        while True:
            if stop():
                raise Stopped()
            if not k.ReadFile(h, address, 1 << 20, ctypes.byref(got), None):
                raise Problem("Reading back %s failed (Windows error %d). Is the card still in the reader?" % (path, ctypes.get_last_error()))
            if not got.value:
                return s.hexdigest()
            s.update(block[:got.value])
            progress(got.value)
    finally:
        k.CloseHandle(h)


def copy(new, target, plan, stop=lambda: False, progress=lambda done, total: None):
    """Copies the files of the plan. Every file is written next to the old one, read back and compared; only when all are right do they take the old ones' places."""
    total, done = sum(s for _, s, _ in plan) * 2 or 1, [0]
    need, free = sum(s for _, s, _ in plan), shutil.disk_usage(target).free
    if free < need + (4 << 20):
        raise Problem("There is not enough free space on the card: %s are needed, %s are free. Nothing was changed." % (megabytes(need), megabytes(free)))

    def more(n):
        done[0] += n
        progress(done[0], total)
    parts = []
    try:
        for n, _, _ in plan:
            to = os.path.join(target, n)
            os.makedirs(os.path.dirname(to), exist_ok=True)
            part = to + ".new"
            parts.append(part)
            h = hashlib.sha256()
            with open(os.path.join(new, n), "rb") as f, open(part, "wb") as g:
                while b := f.read(1 << 20):
                    if stop():
                        raise Stopped()
                    g.write(b)
                    h.update(b)
                    more(len(b))
                g.flush()
                os.fsync(g.fileno())
            if read_back(part, stop, more) != h.hexdigest():
                raise Problem("%s could not be written correctly: the card gives back other data. The old files are still in place. Please try another card or reader." % n)
        for part in parts:
            os.replace(part, part[:-4])
    except OSError as e:
        raise Problem("Copying failed: %s (%s). If the card was pulled out, please run the update again." % (e.strerror, e.filename or target))
    finally:
        for part in parts:
            if os.path.exists(part):
                try:
                    os.remove(part)
                except OSError:
                    pass
