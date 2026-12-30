"""The updater without a window:  python -m eslup TARGET [--installed FOLDER | --development] [--short] [--yes]
--installed: use this Endless Sky folder instead of downloading; --development: today's unfinished build from GitHub, to see what is coming;
--short: without the long test; --yes: copy without asking (only for ordinary folders, never for a removable drive)"""
import argparse, sys, time
from . import card, job
from .project import Problem, Stopped


class Console(job.Ui):
    def __init__(self, yes):
        self.yes, self.start = yes, time.time()

    def say(self, text):
        print("%6.1f s  %s" % (time.time() - self.start, text), flush=True)

    def report(self, text):
        print(text, flush=True)

    def confirm(self, title, text):
        print("\n%s\n%s" % (title, text), flush=True)
        if self.yes:
            print("(--yes)")
            return True
        return input("Type yes: ").strip().lower() == "yes"


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(prog="eslup", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("target")
    ap.add_argument("--installed")
    ap.add_argument("--development", action="store_true")
    ap.add_argument("--short", action="store_true")
    ap.add_argument("--yes", action="store_true")
    a = ap.parse_args()
    try:
        if a.yes and card.Drive(a.target).kind_number == 2:
            raise Problem("--yes is not allowed for a removable drive.")
        job.run(a.target, Console(a.yes), a.installed, a.development, not a.short)
    except Problem as e:
        print("\nSTOP: %s" % e)
        return 1
    except (Stopped, KeyboardInterrupt):
        print("\nStopped. Nothing was copied.")
        return 2
    return 0


sys.exit(main())
