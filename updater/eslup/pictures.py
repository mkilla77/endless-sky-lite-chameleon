"""Pictures on the PC: their sizes (from the file headers) and the JPG files as PNG files, because the converter (eslite/tools/art/mkart.cpp) reads only PNG.

The JPG files are decoded by GDI+, a part of Windows, the same way as for the first card (2026-12-23), so the same picture gives the same bytes in ART.PAK."""
import ctypes, os, struct, threading, zlib
from concurrent.futures import ThreadPoolExecutor

JPG = (".jpg", ".jpeg", ".jpe")
KNOWN = (".png",) + JPG
OTHER = (".avif", ".avifs", ".webp", ".gif", ".bmp", ".tga", ".jxl")   # pictures we cannot read (Endless Sky itself can read AVIF)


class PictureError(Exception):
    pass


def size(path):
    """Width and height of a PNG or JPG file; (0, 0) if the header is not understood."""
    with open(path, "rb") as f:
        head = f.read(24)
        if head[:8] == b"\x89PNG\r\n\x1a\n":
            return struct.unpack(">II", head[16:24])
        if head[:2] != b"\xff\xd8":
            return 0, 0
        f.seek(2)
        while True:
            b = f.read(1)
            if not b:
                return 0, 0
            if b != b"\xff":
                continue
            while b == b"\xff":
                b = f.read(1)
            if not b:
                return 0, 0
            m = b[0]
            if m in (0x00, 0x01, 0xD8) or 0xD0 <= m <= 0xD7:
                continue
            raw = f.read(2)
            if len(raw) < 2:
                return 0, 0
            n = struct.unpack(">H", raw)[0]
            if 0xC0 <= m <= 0xCF and m not in (0xC4, 0xC8, 0xCC):
                h, w = struct.unpack(">xHH", f.read(5))
                return w, h
            f.seek(n - 2, 1)


# ---- GDI+ (gdiplus.dll), called directly
class _Startup(ctypes.Structure):
    _fields_ = [("version", ctypes.c_uint32), ("callback", ctypes.c_void_p), ("a", ctypes.c_int), ("b", ctypes.c_int)]


class _Data(ctypes.Structure):
    _fields_ = [("width", ctypes.c_uint), ("height", ctypes.c_uint), ("stride", ctypes.c_int), ("format", ctypes.c_int), ("scan0", ctypes.c_void_p), ("reserved", ctypes.c_void_p)]


_RGB24 = 0x21808
_lock = threading.Lock()
_dll = None


def _gdi():
    global _dll
    with _lock:
        if _dll is None:
            d = ctypes.WinDLL("gdiplus")
            token = ctypes.c_void_p()
            if d.GdiplusStartup(ctypes.byref(token), ctypes.byref(_Startup(1, None, 0, 0)), None):
                raise PictureError("Windows' picture library (GDI+) did not start")
            p, i = ctypes.c_void_p, ctypes.c_int
            d.GdipCreateBitmapFromScan0.argtypes = [i, i, i, i, p, p]
            d.GdipGetImageGraphicsContext.argtypes = [p, p]
            d.GdipDrawImageRectI.argtypes = [p, p, i, i, i, i]
            d.GdipDeleteGraphics.argtypes = d.GdipDisposeImage.argtypes = [p]
            d.GdipGetImageWidth.argtypes = d.GdipGetImageHeight.argtypes = [p, p]
            d.GdipBitmapLockBits.argtypes = [p, p, ctypes.c_uint, i, p]
            d.GdipBitmapUnlockBits.argtypes = [p, p]
            _dll = d
    return _dll


def decode(path):
    """Width, height and the pixels (R, G, B, line after line) of a JPG file."""
    d = _gdi()
    image, bitmap, graphics = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_void_p()

    def ok(status):
        if status:
            raise PictureError("Windows cannot read the picture %s (GDI+ error %d)" % (path, status))
    ok(d.GdipLoadImageFromFile(ctypes.c_wchar_p(path), ctypes.byref(image)))
    try:
        w, h = ctypes.c_uint(), ctypes.c_uint()
        ok(d.GdipGetImageWidth(image, ctypes.byref(w)))
        ok(d.GdipGetImageHeight(image, ctypes.byref(h)))
        w, h = w.value, h.value
        ok(d.GdipCreateBitmapFromScan0(w, h, 0, _RGB24, None, ctypes.byref(bitmap)))
        ok(d.GdipGetImageGraphicsContext(bitmap, ctypes.byref(graphics)))
        ok(d.GdipDrawImageRectI(graphics, image, 0, 0, w, h))
        data = _Data()
        ok(d.GdipBitmapLockBits(bitmap, (ctypes.c_int * 4)(0, 0, w, h), 1, _RGB24, ctypes.byref(data)))
        raw = bytearray(ctypes.string_at(data.scan0, data.stride * h))
        stride = data.stride
        d.GdipBitmapUnlockBits(bitmap, ctypes.byref(data))
    finally:
        if graphics:
            d.GdipDeleteGraphics(graphics)
        if bitmap:
            d.GdipDisposeImage(bitmap)
        d.GdipDisposeImage(image)
    if stride != w * 3:
        raw = bytearray(b"".join(raw[y * stride:y * stride + w * 3] for y in range(h)))
    raw[0::3], raw[2::3] = raw[2::3], raw[0::3]                         # Windows keeps B, G, R
    return w, h, bytes(raw)


def png(w, h, rgb):
    lines = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    chunk = lambda k, b: struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(lines, 1)) + chunk(b"IEND", b"")


def convert_jpgs(images, out, progress=lambda done, total: None, stop=lambda: False, threads=8):
    """Every JPG below `images` as PNG below `out`, with the same relative name."""
    todo = []
    for d, _, names in os.walk(images):
        todo += [os.path.join(d, n) for n in names if n.lower().endswith(JPG)]
    done = [0]

    def one(path):
        if stop():
            return
        to = os.path.join(out, os.path.splitext(os.path.relpath(path, images))[0] + ".png")
        os.makedirs(os.path.dirname(to), exist_ok=True)
        data = png(*decode(path))
        with open(to, "wb") as f:
            f.write(data)
        with _lock:
            done[0] += 1
        progress(done[0], len(todo))
    if todo:
        _gdi()
    with ThreadPoolExecutor(threads) as pool:
        list(pool.map(one, todo))
    return len(todo)
