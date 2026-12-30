"""An Endless Sky release as a folder: is it complete, which version is it, what is in it."""
import hashlib, os, re
from .project import LEFT_OUT, USED, Problem

NEEDED = ("data", "images", "sounds", "credits.txt", "copyright", "license.txt")


def version_in(text):
    m = re.search(r"^\s*version\s+(\S+)", text, re.M | re.I)
    return m.group(1) if m else None


def number(version):
    """0.11.4 -> (0, 11, 4, 1); 0.11.5-alpha -> (0, 11, 5, 0), so that it comes before 0.11.5."""
    m = re.match(r"v?(\d+(?:\.\d+)*)(.*)", version or "")
    if not m:
        return (0,)
    n = [int(x) for x in m.group(1).split(".")]
    return tuple(n + [0] * (4 - len(n)) + [0 if m.group(2) else 1])


def find(folder):
    """The folder that holds the game: `folder` itself or one directly below it (some archives have one more folder)."""
    try:
        below = [os.path.join(folder, n) for n in sorted(os.listdir(folder))]
    except OSError as e:
        raise Problem("The folder %s cannot be read: %s" % (folder, e.strerror))
    for d in [folder] + [b for b in below if os.path.isdir(b)]:
        if os.path.isdir(os.path.join(d, "data")) and os.path.isdir(os.path.join(d, "images")):
            missing = [n for n in NEEDED if not os.path.exists(os.path.join(d, n))]
            if missing:
                raise Problem("The Endless Sky folder %s is not complete: %s missing." % (d, ", ".join(missing)))
            return Release(d)
    raise Problem("There is no Endless Sky in %s: a folder with \"data\" and \"images\" is needed." % folder)


class Release:
    def __init__(self, folder):
        self.folder, self.mark = os.path.abspath(folder), None
        with open(os.path.join(folder, "credits.txt"), encoding="utf-8", errors="replace") as f:
            self.version = version_in(f.read())
        if not self.version:
            raise Problem("credits.txt in %s does not say which version it is." % folder)
        top = sorted(os.listdir(os.path.join(folder, "data")))
        dirs = [n for n in top if os.path.isdir(os.path.join(folder, "data", n))]
        self.new_folders = [n for n in dirs if n not in LEFT_OUT and n not in USED]
        self.gone_folders = [n for n in USED if n not in dirs and n != "_ui"]   # the screens come from the program's own version
        self.exclude = ",".join("data/" + n for n in dirs if n not in USED)

    def fingerprint(self):
        """Changes when any file of the release changes: the checksum of the downloaded ZIP file, otherwise names, sizes and times."""
        if self.mark:
            return self.mark
        h = hashlib.sha256()
        for part in ("data", "images", "sounds"):
            for d, dirs, files in os.walk(os.path.join(self.folder, part)):
                dirs.sort()
                for n in sorted(files):
                    s = os.stat(os.path.join(d, n))
                    h.update(("%s|%d|%d\n" % (os.path.relpath(os.path.join(d, n), self.folder), s.st_size, s.st_mtime)).encode())
        return h.hexdigest()[:16]
