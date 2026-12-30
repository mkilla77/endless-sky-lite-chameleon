"""Turns a release folder into the files for the card, and tests them. The work itself is done by box/convert.sh."""
import hashlib, json, os, re, shutil, threading, time
from concurrent.futures import ThreadPoolExecutor, wait
from . import VERSION, box, pictures
from .project import BIN, GAME, PROJECT, UPDATER, WORK, Problem, Stopped, sha256

SCRIPTS = ["round", "first", "shop", "pilots", "menu", "death", "battle", "battle10", "quit", "random1", "random2", "random3"]
LONG = "long"
TOUR = 3545                                                                    # seconds of play in the long script
TOP = 0x1D80000                                                                # the end of the game's memory (eslite/tools/mkgame.py, port/include/hwmap.h)
CORES = os.cpu_count() or 4


def tools_key():
    """The updater's tools belong to one game program and one set of sources outside eslite/src (which another session may be changing)."""
    h = hashlib.sha256()
    for p in (GAME, os.path.join(UPDATER, "native", "check.cpp"), os.path.join(UPDATER, "box", "buildcheck.sh"), os.path.join(PROJECT, "eslite", "tools", "art", "mkart.cpp")):
        h.update(sha256(p).encode())
    for n in sorted(os.listdir(os.path.join(PROJECT, "board", "emu"))):
        if n.endswith((".h", ".cpp")):
            h.update(sha256(os.path.join(PROJECT, "board", "emu", n)).encode())
    return h.hexdigest()


def make_tools(say, stop):
    note, key = os.path.join(BIN, "tools.json"), tools_key()
    have = json.load(open(note)) if os.path.exists(note) else {}
    if have.get("key") == key and all(os.path.exists(os.path.join(BIN, n)) for n in ("escheck", "mkart", "emu")):
        return
    say("Building the updater's tools for the current game program")
    try:
        box.build_tools(stop)
    except Problem:
        if have:                                                               # the sources are being changed right now: the old tools still work
            say("The tools could not be rebuilt; the earlier ones are used.")
            return
        raise
    json.dump({"key": key}, open(note, "w"))


def key_of(release):
    """One conversion belongs to one release, one game program and one version of the scripts."""
    h = hashlib.sha256((VERSION + release.fingerprint() + sha256(GAME)).encode())
    for n in ["native/check.cpp", "eslup/pictures.py", "eslup/convert.py"] + sorted("box/" + n for n in os.listdir(os.path.join(UPDATER, "box"))):
        h.update(sha256(os.path.join(UPDATER, n)).encode())
    return h.hexdigest()[:12]


def keep_pictures(out):
    """Pictures that our program asks for by name, but that the release no longer has: they stay as they are in the program's own version.
    Writes sprites-new.tsv (what the converter has to do), kept.txt (names to take over) and completes sprites.tsv. Returns the names."""
    def table(path):
        with open(path, encoding="utf-8") as f:
            return f.readline(), [l.rstrip("\n").split("\t") for l in f if l.strip()]
    path = os.path.join(out, "sprites.tsv")
    head, rows = table(path)
    old = dict(table(os.path.join(PROJECT, "eslite", "assets", "sprites.tsv"))[1])
    gone = [n for n, r in rows if float(r.split()[0]) < 1 or int(r.split()[2]) < 1]
    kept = [n for n in gone if n in old]
    with open(os.path.join(out, "sprites-new.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.write(head + "".join("%s\t%s\n" % (n, r) for n, r in rows if n not in gone))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(head + "".join("%s\t%s\n" % (n, old[n] if n in kept else r) for n, r in rows))
    with open(os.path.join(out, "kept.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(n + "\n" for n in kept))
    return kept


def convert(release, out, say, step, stop, scripts=SCRIPTS, tested=lambda name, ok, line: None):
    """Makes out/card from the release and plays the test scripts with it. Returns a report; report["failed"] is empty when all is well.
    say(text): a line for the user; step(done 0..1): progress; stop(): True when the user wants to stop; tested(...): after every script."""
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "log.txt"), "w").close()
    if release.gone_folders:
        raise Problem("This release no longer has the data folder \"%s\", so our program cannot use it. The game program must be adapted first." % release.gone_folders[0])
    strange = [os.path.relpath(os.path.join(d, n), release.folder) for d, _, f in os.walk(os.path.join(release.folder, "images")) for n in f if n.lower().endswith(pictures.OTHER)]
    if strange:
        raise Problem("This release has %d pictures in a format our converter does not know yet, for example %s. The converter must be extended first." % (len(strange), strange[0]))
    with open(os.path.join(out, "exclude.txt"), "w", newline="\n") as f:
        f.write(release.exclude)
    times = {}

    def timed(name, work):
        t = time.time()
        r = work()
        times[name] = round(time.time() - t, 1)
        return r

    with box.Box(release.folder, out, stop) as b, ThreadPoolExecutor(4) as pool:
        def sh(name, what, jobs=8):
            return timed(name, lambda: b.run("env", "J=%d" % jobs, "bash", "/upd/box/convert.sh", name, what=what)[1])

        def together(*work):                                                   # all at once; the first problem is reported
            f = [pool.submit(w) for w in work]
            for x in f:
                x.exception()
            errors = [x.exception() for x in f if x.exception()]
            for e in errors:
                if not isinstance(e, Stopped):
                    raise e
            if errors:
                raise errors[0]
            return [x.result() for x in f]

        def sizes():
            root = os.path.join(release.folder, "images")
            rows = []
            for d, _, names in os.walk(root):
                for n in names:
                    if n.lower().endswith(pictures.KNOWN):
                        p = os.path.join(d, n)
                        rows.append((os.path.relpath(p, release.folder).replace(os.sep, "/"), *pictures.size(p)))
            bad = [r[0] for r in rows if not r[1] or not r[2]]
            if bad:
                raise Problem("%d pictures of this release cannot be read, for example %s." % (len(bad), bad[0]))
            with open(os.path.join(out, "images.tsv"), "w", encoding="utf-8", newline="\n") as f:
                f.write("# path\twidth\theight  (from the file headers)\n" + "".join("%s\t%d\t%d\n" % r for r in sorted(rows)))
            return len(rows)

        def jpgs():
            to = os.path.join(out, "jpg")
            shutil.rmtree(to, ignore_errors=True)
            os.makedirs(to)
            return pictures.convert_jpgs(os.path.join(release.folder, "images"), to, stop=stop)

        say("Reading the release")
        n = together(lambda: timed("sizes", sizes), lambda: timed("jpg", jpgs), lambda: sh("copy", "Copying the release into the work container"))[0]
        step(.15)
        say("Checking the game's data")
        sh("fonts", "Reading the letters")
        sh("check", "Loading the game's data with our program")
        kept = keep_pictures(out)
        step(.25)
        say("Converting %d pictures, the outlines and the sounds" % n)
        together(lambda: sh("pictures", "Converting the pictures", max(2, CORES * 3 // 4)), lambda: sh("outlines", "Tracing the outlines", max(2, CORES // 2)), lambda: sh("sounds", "Converting the sounds"))
        sh("merge", "Putting pictures and sounds together")
        step(.45)
        say("Loading the game once and saving its memory")
        text = sh("game", "Making the game file")
        shutil.rmtree(os.path.join(out, "jpg"), ignore_errors=True)
        step(.5)
        say("Testing: %d scripts play the game in the emulator" % len(scripts))
        shutil.rmtree(os.path.join(out, "test"), ignore_errors=True)
        lines, lock, tour = {}, threading.Lock(), [0]
        short = len([n for n in scripts if n != LONG])

        def advance():                                                         # the long tour takes far longer than all others together
            done = len([n for n in lines if n != LONG]) / (short or 1)
            step(.5 + .5 * ((.15 * done + .85 * (1 if LONG in lines else tour[0])) if LONG in scripts else done))

        def follow():                                                          # how far the tour is, from the times in its log
            try:
                with open(os.path.join(out, "test", LONG + ".txt"), "rb") as f:
                    f.seek(max(0, os.path.getsize(f.name) - 2000))
                    seen = re.findall(rb"^TIME (\d+)", f.read(), re.M)
                tour[0] = min(.99, int(seen[-1]) / TOUR) if seen else 0
            except OSError:
                pass
            with lock:
                advance()

        def play(name):
            code, result = b.run("bash", "/upd/box/test.sh", name, what="The test " + name, check=False)
            line = next((l for l in result.splitlines() if l.startswith(("ok ", "BAD "))), "BAD %s | no answer" % name)
            with lock:
                lines[name] = line
                advance()
            tested(name, code == 0 and line.startswith("ok "), line)

        t = time.time()
        with ThreadPoolExecutor(max(2, CORES * 3 // 8)) as players:
            waiting = {players.submit(play, n) for n in scripts}
            while waiting:
                done, waiting = wait(waiting, 2)
                for f in done:
                    f.result()
                if LONG in scripts and LONG not in lines:
                    follow()
        times["tests"] = round(time.time() - t, 1)
    heap = max([int(l.rsplit("|", 1)[1].strip() or "0", 16) for l in lines.values() if l.count("|") == 2] or [0])
    return {"times": times, "kept": kept, "ready": next((l for l in text.splitlines() if l.startswith("READY")), ""), "tests": lines, "heap": heap, "room": TOP - heap,
            "failed": [n for n in scripts if not lines[n].startswith("ok ")]}

