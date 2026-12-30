"""The newest Endless Sky on GitHub: which one it is, what changed in its program, downloading and unpacking. Only public addresses, nothing about the user is sent."""
import json, os, shutil, time, urllib.error, urllib.request, zipfile
from .project import WORK, Problem, Stopped, megabytes, sha256
from .release import find

API = "https://api.github.com/repos/endless-sky/endless-sky/"
HEAD = {"User-Agent": "eslite-updater", "Accept": "application/vnd.github+json"}
DOWNLOADS = os.path.join(WORK, "download")


def _get(url, timeout=30):
    try:
        return urllib.request.urlopen(urllib.request.Request(url, headers=HEAD), timeout=timeout)
    except urllib.error.HTTPError as e:
        if e.code in (403, 429):
            raise Problem("GitHub answers only a limited number of questions per hour. Please try again later.")
        raise Problem("GitHub answered with error %d. Please try again later." % e.code)
    except (urllib.error.URLError, OSError) as e:
        raise Problem("GitHub cannot be reached. Is the internet connection working? (%s)" % getattr(e, "reason", e))


def _json(path):
    with _get(API + path) as r:
        return json.load(r)


class Offer:
    """A release that can be downloaded."""
    def __init__(self, r):
        self.tag, self.date = r["tag_name"], r["published_at"][:10]
        zips = [a for a in r["assets"] if a["name"].lower().endswith(".zip") and "win" in a["name"].lower()]
        zips.sort(key=lambda a: "win64" not in a["name"].lower())
        if not zips:
            raise Problem("The release %s on GitHub has no ZIP file for Windows (yet). Please try again later." % self.tag)
        a = zips[0]
        self.name, self.size, self.url, self.digest = a["name"], a["size"], a["browser_download_url"], (a.get("digest") or "").removeprefix("sha256:")
        if self.tag == "continuous":
            self.date = a["updated_at"][:10]
        if not self.url.startswith("https://github.com/endless-sky/endless-sky/releases/download/") or os.path.basename(self.name) != self.name:
            raise Problem("The download address on GitHub looks wrong: " + self.url)

    @property
    def version(self):
        return self.tag.removeprefix("v")


def newest(development=False):
    """The newest finished release; development: today's unfinished build, for tests."""
    return Offer(_json("releases/tags/continuous" if development else "releases/latest"))


def program_changes(old, new_tag):
    """What happened to Endless Sky's own program between two versions: {"files": n, "more": bool, "commits": n}; None if GitHub does not know."""
    try:
        c = _json("compare/v%s...%s" % (old, new_tag))
    except Problem:
        return None
    f = c.get("files") or []
    return {"files": sum(x["filename"].startswith("source/") for x in f), "more": len(f) >= 300, "commits": c.get("total_commits", 0)}


def download(offer, progress=lambda done, total: None, stop=lambda: False):
    """The ZIP file on the disk, checked. A file that is there already is used again."""
    folder = os.path.join(DOWNLOADS, offer.tag)
    path = os.path.join(folder, offer.name)
    if os.path.exists(path) and os.path.getsize(path) == offer.size and (not offer.digest or sha256(path, stop) == offer.digest):
        progress(offer.size, offer.size)
        return path
    os.makedirs(folder, exist_ok=True)
    free = shutil.disk_usage(folder).free
    if free < offer.size * 4:
        raise Problem("Drive %s needs %s of free space for this update and has only %s." % (os.path.splitdrive(folder)[0], megabytes(offer.size * 4), megabytes(free)))
    part, done, last = path + ".part", 0, 0
    try:
        with _get(offer.url, 60) as r, open(part, "wb") as f:
            while b := r.read(1 << 18):
                if stop():
                    raise Stopped()
                f.write(b)
                done += len(b)
                if time.time() - last > .2:
                    last = time.time()
                    progress(done, offer.size)
        if done != offer.size:
            raise Problem("The download stopped too early. Please try again.")
        if offer.digest and sha256(part, stop) != offer.digest:
            raise Problem("The downloaded file is damaged (its checksum differs from the one on GitHub). Please try again.")
        os.replace(part, path)
    except OSError as e:
        raise Problem("The download broke off: %s. Please try again." % e)
    finally:
        if os.path.exists(part):
            os.remove(part)
    for d in os.listdir(DOWNLOADS):                                            # one downloaded version is enough
        if d != offer.tag and os.path.isdir(os.path.join(DOWNLOADS, d)):
            shutil.rmtree(os.path.join(DOWNLOADS, d), ignore_errors=True)
    return path


def unpack(path, progress=lambda done, total: None, stop=lambda: False):
    """Unpacks data, images, sounds and the texts (no programs) next to the ZIP file and returns the release."""
    to = os.path.join(os.path.dirname(path), "unpacked")
    shutil.rmtree(to, ignore_errors=True)
    try:
        with zipfile.ZipFile(path) as z:
            todo = [i for i in z.infolist() if not i.is_dir() and not i.filename.lower().endswith((".exe", ".dll"))]
            total, done = sum(i.file_size for i in todo) or 1, 0
            if total > 4e9 or shutil.disk_usage(os.path.dirname(path)).free < total + 1e9:
                raise Problem("There is not enough free space on drive %s to unpack the release." % os.path.splitdrive(path)[0])
            for i in todo:
                if stop():
                    raise Stopped()
                z.extract(i, to)                                               # zipfile keeps every name inside `to`
                done += i.file_size
                progress(done, total)
    except zipfile.BadZipFile:
        raise Problem("The downloaded file is not a proper ZIP file. Please delete %s and try again." % os.path.dirname(path))
    return find(to)
