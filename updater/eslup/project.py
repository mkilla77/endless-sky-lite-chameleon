"""Where everything is, and the errors that are meant for the user."""
import hashlib, os

UPDATER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = os.path.dirname(UPDATER)
WORK = os.path.join(UPDATER, "work")
BIN = os.path.join(UPDATER, "bin")
GAME = os.path.join(PROJECT, "eslite", "build", "final", "game.elf")           # the finished game program
SOURCE = os.path.join(PROJECT, "upstream", "endless-sky")                       # the Endless Sky source it was built from
PROGRAM_DATA = os.path.join(SOURCE, "data")
IMAGE = "gamecore-stage1"

# The folders of data that our game leaves out, as in eslite/tools/mkgame.sh: only human space fits into the memory.
LEFT_OUT = ["_deprecated", "avgi", "bunrodea", "coalition", "drak", "gegno", "hai", "iije", "incipias", "kahet", "korath", "pug", "quarg", "remnant", "rulei",
            "sheragi", "successors", "vyrmeid", "wanderer"]
USED = ["_ui", "human"]                                                        # and all single files directly in data/


class Problem(Exception):
    """Something the user has to know about; the text is shown as it is."""


class Stopped(Exception):
    """The user pressed Stop."""


def sha256(path, stop=lambda: False, progress=lambda n: None):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while b := f.read(1 << 20):
            if stop():
                raise Stopped()
            h.update(b)
            progress(len(b))
    return h.hexdigest()


def megabytes(n):
    return "%d KB" % (n // 1000 + 1) if n < 1e6 else "%.0f MB" % (n / 1e6) if n < 1e9 else "%.1f GB" % (n / 1e9)
