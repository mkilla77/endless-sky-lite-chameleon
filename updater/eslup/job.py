"""The whole update, from the choice to the card. The window (gui.py) and the command line (__main__.py) both use it."""
import datetime, json, msvcrt, os, re, shutil
from . import VERSION, box, card, content, convert, github, words
from .project import GAME, SOURCE, WORK, Problem, megabytes, sha256
from .release import find, number, version_in

BUILD = os.path.join(WORK, "build")
MEANING = {"round": "a whole round: buy a ship, trade, jump, land, fight", "first": "a new pilot and the first planet", "shop": "the ship dealer", "pilots": "two pilots", "menu": "the title menu",
           "death": "losing the ship and loading the game again", "battle": "a large battle", "battle10": "a battle of 10 ships", "quit": "Quit, back to the C64", "random1": "random keys, part 1",
           "random2": "random keys, part 2", "random3": "random keys, part 3", "long": "an hour's tour through 13 systems"}


def program_version():
    with open(os.path.join(SOURCE, "credits.txt"), encoding="utf-8", errors="replace") as f:
        return version_in(f.read())


class Ui:
    """What the job tells and asks; the window and the command line fill it in."""
    def say(self, text): pass                      # one line about what is going on
    def report(self, text): pass                   # text for the user to read
    def progress(self, done): pass                 # 0..1
    def stopped(self): return False
    def confirm(self, title, text): return False   # the question before copying


class Failed(Problem):
    """The result did not pass; nothing was copied."""


def why(line):
    """What a failed test means, from the line of box/test.sh."""
    m = re.search(r"did not happen: ([\w ]+?)(?: SCRIPT| END|$|\s*$)", line)
    if "out of memory" in line:
        return "the memory was full"
    if m:
        return "\"%s\" was expected and did not happen" % m.group(1).strip()
    if "did not reach its end" in line:
        return "the game crashed" if "exit 1" in line or "FAULT" in line else "the game stopped answering"
    return line.split("|", 1)[-1].strip()


def refusal(report, lost, version):
    """Why nothing is copied after failed tests."""
    text = "Nothing was copied. %d of %d tests failed:\n%s" % (len(report["failed"]), len(report["tests"]), "\n".join("- %s: %s" % (MEANING.get(n, n), why(report["tests"][n])) for n in report["failed"]))
    if lost:
        text += ("\n\nThe likely reason: the new data is written in a way our program does not understand yet (%s). The game program must first be brought to version %s; that needs a new version of this updater."
                 % (", ".join('"%s"' % u.word for u in lost), version))
    return text


class Lock:
    """Only one update at a time: a second window would use the same work folder."""
    def __enter__(self):
        os.makedirs(WORK, exist_ok=True)
        self.f = open(os.path.join(WORK, "lock"), "a+")
        try:
            self.f.seek(0)
            msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            self.f.close()
            raise Problem("An update is already running in another window.")

    def __exit__(self, *_):
        self.f.seek(0)
        msvcrt.locking(self.f.fileno(), msvcrt.LK_UNLCK, 1)
        self.f.close()


class Status:
    """What is on the card and what is available, for the lines at the top of the window."""
    def __init__(self, target, offer=None, installed=None):
        self.own, self.card, details = program_version(), None, {}
        if target and os.path.isdir(target):
            self.card, details = card.version(target)
        self.new = offer.version if offer else installed.version if installed else None
        self.date = offer.date if offer else ""
        self.same_program = details.get("Program checksum") == sha256(GAME)[:16] if os.path.exists(GAME) else False
        self.up_to_date = bool(self.card and self.new == self.card.split(" ")[0] and self.same_program)

    def text(self):
        if self.card is None:
            return "There is no ES-lite here yet; everything will be copied."
        if self.new is None:
            return ""
        have = self.card.split(" ")[0]
        if self.up_to_date:
            return "Up to date: the card has this version and the current game program."
        if have == self.new:
            return "The card has this version. An update only compares the files and brings the current game program."
        if number(self.new) < number(have):
            return "Careful: the card is NEWER than this version."
        if number(self.new) > number(self.own):
            return "A newer version. Its content can be converted; its program changes need a new game program (made from %s now)." % self.own
        return "A newer version for the card."


def _span(ui, a, b):
    return lambda x: ui.progress(a + (b - a) * x)


def explain(release, report, out, target, changes):
    """The report in plain words: content, program, unknown keywords, tests."""
    own, lines = program_version(), []
    lines.append("Endless Sky %s, our game program is made from %s." % (release.version, own))
    old = os.path.join(target, "ESLITE", "DATA.PAK")
    lines += ["", "CONTENT (converted by itself)"]
    new = content.of_release(release)
    if os.path.isfile(old):
        try:
            c = content.changes(content.of_card(old), new)
            lines += c or ["  the same as on the card"]
        except (OSError, ValueError):
            lines.append("  the old content on the card cannot be read, so there is no comparison")
    else:
        lines.append("  %d ships, %d outfits, %d missions" % tuple(sum(k[0] == x for k in new) for x in ("ship", "outfit", "mission")))
    if release.new_folders:
        lines.append("  NEW FOLDERS, left out because only human space fits into the memory: " + ", ".join(release.new_folders))
    lines += ["", "PROGRAM (Endless Sky's own C++ code)"]
    if number(release.version) <= number(own):
        lines.append("  nothing is missing: our program is made from this version" if release.version == own else "  our program is newer than this release")
    else:
        what = "%s%d changed files" % ("at least " if changes["more"] else "", changes["files"]) if changes else "changes"
        lines += ["  NOT INCLUDED: %s since %s. They need our patch merged into the new source and a new build, which comes with a new version of this updater." % (what, own),
                  "  The screens, the game rules and the key settings stay those of %s, because they belong to the program." % own]
        if report["kept"]:
            lines.append("  Pictures the program needs, but the release no longer has, taken from %s: %s" % (own, ", ".join(report["kept"])))
    unknown = words.unknown(os.path.join(out, "used.log"), release)
    lost = [u for u in unknown if u.lost]
    lines += ["", "KEYWORDS OUR PROGRAM DOES NOT UNDERSTAND"]
    if unknown:
        lines += ["  %d keywords in %d places. The program skips them, so these things do not work:" % (len(unknown), sum(u.count for u in unknown))] + words.text(unknown)
    else:
        lines.append("  none")
    failed = report["failed"]
    lines += ["", "TESTS (the game played by scripts in the emulator)"]
    for n, l in sorted(report["tests"].items(), key=lambda t: list(MEANING).index(t[0]) if t[0] in MEANING else 99):
        ok, seen = l.startswith("ok "), [x.strip() for x in l.split("|")[1:]]
        lines.append("  %-6s %s%s" % ("ok" if ok else "FAILED", MEANING.get(n, n), "" if ok and not (seen and seen[0]) else ": " + (seen[0] if ok else why(l))))
    room = report["room"]
    lines.append("  Memory: %.1f of 29.5 MB used at most by program and data, at least %.1f MB left for pictures" % (report["heap"] / 2**20, room / 2**20))
    return lines, unknown, lost, failed


def run(target, ui, installed=None, development=False, long=True):
    """The update. installed: folder of an installed copy, otherwise the newest release is downloaded. Returns the lines of the last report."""
    with Lock():
        try:
            return _run(target, ui, installed, development, long)
        finally:
            for d in os.listdir(github.DOWNLOADS) if os.path.isdir(github.DOWNLOADS) else []:   # the ZIP file stays, the unpacked copy is no longer needed
                shutil.rmtree(os.path.join(github.DOWNLOADS, d, "unpacked"), ignore_errors=True)


def _run(target, ui, installed, development, long):
    card.check_target(target)
    drive = card.Drive(target)
    if shutil.disk_usage(WORK).free < 2e9:
        raise Problem("Drive %s needs 2 GB of free space for the conversion." % os.path.splitdrive(WORK)[0])
    ui.say("Checking Docker and the game program")
    if not os.path.exists(GAME):
        raise Problem("The finished game program is missing: " + GAME)
    box.ready()
    offer, changes, own = None, None, program_version()
    if installed:
        release = find(installed)
    else:
        ui.say("Asking GitHub for the newest release")
        offer = github.newest(development)
        ui.say("Downloading Endless Sky %s (%s)" % (offer.version, megabytes(offer.size)))
        path = github.download(offer, lambda d, t: ui.progress(.25 * d / t), ui.stopped)
        ui.say("Unpacking")
        release = github.unpack(path, lambda d, t: ui.progress(.25 + .03 * d / t), ui.stopped)
        release.mark = offer.digest or sha256(path)
    if number(release.version) > number(own):
        changes = github.program_changes(own, offer.tag if offer else "v" + release.version)
    start = 0 if installed else .28
    os.makedirs(BUILD, exist_ok=True)
    key = convert.key_of(release)
    out = os.path.join(BUILD, key)
    note = os.path.join(out, "report.json")
    report = None
    if os.path.exists(note):
        with open(note, encoding="utf-8") as f:
            report = json.load(f)
        if (long and convert.LONG not in report["tests"]) or any(not os.path.exists(os.path.join(out, "card", n)) or sha256(os.path.join(out, "card", n)) != h for n, h in report["files"].items()):
            report = None
        else:
            ui.say("This version was converted and tested before; its files are used again")
    if not report:
        for d in os.listdir(BUILD):                                            # one finished conversion is enough
            shutil.rmtree(os.path.join(BUILD, d), ignore_errors=True)
        convert.make_tools(ui.say, ui.stopped)
        scripts = ([convert.LONG] if long else []) + convert.SCRIPTS
        report = convert.convert(release, out, ui.say, _span(ui, start, .92), ui.stopped, scripts, lambda n, ok, line: ui.say("Test %s: %s" % ("passed" if ok else "FAILED", MEANING.get(n, n))))
        files = os.path.join(out, "card", "ESLITE")
        with open(os.path.join(files, "VERSION.TXT"), "w", encoding="utf-8", newline="\r\n") as f:
            f.write("Endless Sky: %s\nGame program: %s, built %s\nProgram checksum: %s\nConverted: %s, updater %s\n" % (release.version if not development else release.version + " of " + offer.date, own,
                    datetime.date.fromtimestamp(os.path.getmtime(GAME)), sha256(GAME)[:16], datetime.date.today(), VERSION))
        report["files"] = {n: sha256(os.path.join(out, "card", n)) for n in card.files(os.path.join(out, "card"))}
    lines, unknown, lost, failed = explain(release, report, out, target, changes)
    with open(os.path.join(out, "REPORT.TXT"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    ui.report("\n".join(lines))
    if failed:
        raise Failed(refusal(report, lost, release.version) + "\n\nThe report and the logs are in %s." % out)
    if report["room"] < 1 << 20:                                               # one picture can need 1 MB (mkart)
        raise Failed("Nothing was copied. The game no longer fits into the Chameleon's memory: only %.1f MB are left for pictures, and one picture alone can need 1 MB." % (report["room"] / 2**20))
    with open(note, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=1)
    ui.say("Comparing with the files on the card")
    plan = card.compare(os.path.join(out, "card"), target, ui.stopped, lambda d, t: ui.progress(.92 + .02 * d / t))
    if all(n.endswith("VERSION.TXT") for n, _, _ in plan) and card.version(target)[0]:
        ui.progress(1)
        ui.report("\nThe card is up to date: every game file on it is the same already. Nothing was copied.")
        return lines
    drive, count = card.Drive(target), "%d file%s" % (len(plan), "" if len(plan) == 1 else "s")
    text = "%s (%s) to %s\n\nDrive %s\n\n%s\n" % (count, megabytes(sum(s for _, s, _ in plan)), target, drive, "\n".join("%s  (%s, %s)" % (n, megabytes(s), w) for n, s, w in plan))
    if drive.system.upper() != "FAT32" and drive.is_root:
        text += "\nCareful: this drive is formatted as %s. The Chameleon reads only FAT32 cards.\n" % drive.system
    if not drive.is_root:
        text += "\nThis is a folder, not the root of a card. For the Chameleon, its contents must lie in the root of the card.\n"
    if unknown:
        text += "\nOur program does not understand %d new keywords of this version (see the report); those things will not work.\n" % len(unknown)
    if not ui.confirm("Copy to %s \"%s\"?" % (drive.root[:2], drive.name), text + "\nCopy now?"):
        ui.report("\nNothing was copied, as you wished. The converted files stay ready, so the next time goes quickly.")
        return lines
    now = card.Drive(target)
    if (now.name, now.serial, now.total) != (drive.name, drive.serial, drive.total) or card.compare(os.path.join(out, "card"), target, ui.stopped) != plan:
        raise Problem("The card was changed while the question was open. Nothing was copied; please press Update again.")
    ui.say("Copying to %s and checking every file" % drive.root[:2])
    card.copy(os.path.join(out, "card"), target, plan, ui.stopped, lambda d, t: ui.progress(.94 + .06 * d / t))
    ui.progress(1)
    ui.report("\nDone: %s copied to %s and checked.%s" % (count, target, " Please eject the card in Windows before you take it out." if drive.kind_number == 2 else ""))
    return lines
