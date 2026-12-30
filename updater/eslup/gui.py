"""The window. The work runs in a second thread (job.py); this file only shows it and asks the user."""
import ctypes, json, os, queue, threading, tkinter as tk
from tkinter import filedialog, messagebox, scrolledtext, ttk
from . import VERSION, card, github, job
from .project import WORK, Problem, Stopped, megabytes
from .release import find

SETTINGS = os.path.join(WORK, "settings.json")
GAME_FOLDER = r"C:\Program Files (x86)\Steam\steamapps\common\Endless Sky"


class Window(job.Ui):
    def __init__(self, root, settings=SETTINGS):
        self.root, self.settings, self.queue, self.thread, self.stop_wish, self.offer, self.offer_text = root, settings, queue.Queue(), None, False, None, "asking GitHub ..."
        root.title("ES-lite Updater %s" % VERSION)
        root.minsize(820, 600)
        old = {}
        try:
            with open(settings, encoding="utf-8") as f:
                old = json.load(f)
        except (OSError, ValueError):
            pass
        self.target = tk.StringVar(value=old.get("target", ""))
        self.source = tk.StringVar(value=old.get("source", "download"))
        self.installed = tk.StringVar(value=old.get("installed", GAME_FOLDER if os.path.isdir(GAME_FOLDER) else ""))
        self.long = tk.BooleanVar(value=old.get("long", True))
        big = ("Segoe UI", 12, "bold")
        ttk.Style().configure("Big.TButton", font=big, padding=10)
        f = ttk.Frame(root, padding=14)
        f.pack(fill="both", expand=True)
        f.columnconfigure(1, weight=1)
        ttk.Label(f, text="1. Where is the game?", font=big).grid(row=0, column=0, columnspan=3, sticky="w")
        ttk.Label(f, text="SD card or folder").grid(row=1, column=0, sticky="w", padx=(18, 8), pady=4)
        self.box = ttk.Combobox(f, textvariable=self.target, postcommand=self.list_cards)
        self.box.grid(row=1, column=1, sticky="ew")
        self.browse1 = ttk.Button(f, text="Choose ...", command=self.choose_target)
        self.browse1.grid(row=1, column=2, padx=(8, 0))
        self.on_card = ttk.Label(f, text="")
        self.on_card.grid(row=2, column=1, columnspan=2, sticky="w", pady=(0, 10))
        ttk.Label(f, text="2. Which Endless Sky?", font=big).grid(row=3, column=0, columnspan=3, sticky="w")
        self.radio1 = ttk.Radiobutton(f, text="Download the newest version", variable=self.source, value="download", command=self.refresh)
        self.radio1.grid(row=4, column=0, sticky="w", padx=(18, 8), pady=4)
        self.newest = ttk.Label(f, text="")
        self.newest.grid(row=4, column=1, columnspan=2, sticky="w")
        self.radio2 = ttk.Radiobutton(f, text="Use an installed copy", variable=self.source, value="installed", command=self.refresh)
        self.radio2.grid(row=5, column=0, sticky="w", padx=(18, 8), pady=4)
        self.entry2 = ttk.Entry(f, textvariable=self.installed)
        self.entry2.grid(row=5, column=1, sticky="ew")
        self.browse2 = ttk.Button(f, text="Choose ...", command=self.choose_installed)
        self.browse2.grid(row=5, column=2, padx=(8, 0))
        self.advice = ttk.Label(f, text="", foreground="#004f9e", wraplength=760, justify="left")
        self.advice.grid(row=6, column=0, columnspan=3, sticky="w", padx=(18, 0), pady=(4, 6))
        self.check = ttk.Checkbutton(f, text="Also play the hour-long tour as a test (about 7 minutes more; best for a new version)", variable=self.long)
        self.check.grid(row=7, column=0, columnspan=3, sticky="w", padx=(18, 0))
        self.button = ttk.Button(f, text="Update", style="Big.TButton", command=self.press)
        self.button.grid(row=8, column=0, columnspan=3, sticky="ew", pady=12)
        self.bar = ttk.Progressbar(f, maximum=1000)
        self.bar.grid(row=9, column=0, columnspan=3, sticky="ew")
        self.status = ttk.Label(f, text="Ready. Nothing is copied before you have seen a question with the drive's name.")
        self.status.grid(row=10, column=0, columnspan=3, sticky="w", pady=(4, 8))
        self.text = scrolledtext.ScrolledText(f, height=18, wrap="word", font=("Consolas", 10), state="disabled")
        self.text.grid(row=11, column=0, columnspan=3, sticky="nsew")
        f.rowconfigure(11, weight=1)
        self.widgets = [self.box, self.browse1, self.radio1, self.radio2, self.entry2, self.browse2, self.check]
        if not self.target.get():
            with_game = [r for r in card.removable() if card.version(r)[0]]
            if len(with_game) == 1:
                self.target.set(with_game[0])
        for v in (self.target, self.installed):
            v.trace_add("write", lambda *_: self.later())
        self.wait = None
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.pumping = root.after(100, self.pump)
        threading.Thread(target=self.ask_github, daemon=True).start()
        self.refresh()

    # ---- the lines at the top
    def later(self):
        if self.wait:
            self.root.after_cancel(self.wait)
        self.wait = self.root.after(400, self.refresh)

    def ask_github(self):
        try:
            o = github.newest()
            self.queue.put(("offer", o, "Endless Sky %s of %s (%s)" % (o.version, o.date, megabytes(o.size))))
        except Problem as e:
            self.queue.put(("offer", None, str(e)))

    def refresh(self):
        self.wait = None
        t = self.target.get().strip()
        there = bool(t) and os.path.isdir(t)
        installed = None
        self.newest.configure(text=self.offer_text)
        if self.source.get() == "installed":
            try:
                installed = find(self.installed.get().strip())
            except Problem as e:
                self.advice.configure(text=str(e))
        s = job.Status(t if there else "", self.offer if self.source.get() == "download" else None, installed)
        self.on_card.configure(text="Please choose the SD card, or any folder." if not t else "This folder does not exist, or the card is not in the reader." if not there else
                               "On it now: Endless Sky %s" % s.card if s.card else "On it now: no ES-lite")
        if installed or self.source.get() == "download":
            self.advice.configure(text=("Version there: %s.  " % installed.version if installed else "") + (s.text() if there else ""))
        self.now = s

    def list_cards(self):
        self.box.configure(values=card.removable())

    def choose_target(self):
        d = filedialog.askdirectory(title="The SD card, or any folder", initialdir=self.target.get() or None, mustexist=True)
        if d:
            self.target.set(os.path.normpath(d))

    def choose_installed(self):
        d = filedialog.askdirectory(title="The folder of the installed Endless Sky (it is only read)", initialdir=self.installed.get() or None, mustexist=True)
        if d:
            self.installed.set(os.path.normpath(d))
            self.source.set("installed")
            self.refresh()

    # ---- the button
    def press(self):
        if self.thread:
            self.stop_wish = True
            self.button.configure(text="Stopping ...", state="disabled")
            return
        self.refresh()
        t = self.target.get().strip()
        try:
            card.check_target(t)
        except Problem as e:
            messagebox.showinfo("ES-lite Updater", str(e), parent=self.root)
            return
        if self.now.up_to_date and not messagebox.askyesno("ES-lite Updater", "This card already has Endless Sky %s and the current game program.\n\nConvert and compare anyway?" % self.now.card, parent=self.root):
            return
        self.save()
        self.stop_wish = False
        self.write(None)
        self.bar.configure(value=0)
        for w in self.widgets:
            w.configure(state="disabled")
        self.button.configure(text="Stop")
        installed = self.installed.get().strip() if self.source.get() == "installed" else None
        self.thread = threading.Thread(target=self.work, args=(t, installed, self.long.get()), daemon=True)
        self.thread.start()

    def work(self, target, installed, long):
        try:
            job.run(target, self, installed, long=long)
            end = ("ok", "Finished.")
        except Stopped:
            end = ("stop", "Stopped. Nothing was copied.")
        except Problem as e:
            end = ("problem", str(e))
        except Exception as e:                                                 # a fault of this program: show it instead of staying silent
            import traceback
            os.makedirs(WORK, exist_ok=True)
            with open(os.path.join(WORK, "error.txt"), "w", encoding="utf-8") as f:
                f.write(traceback.format_exc())
            end = ("problem", "The updater itself failed (%s: %s). The details are in %s." % (type(e).__name__, e, os.path.join(WORK, "error.txt")))
        self.queue.put(("end",) + end)

    # ---- called by the job, from its own thread
    def say(self, text):
        self.queue.put(("say", text))

    def report(self, text):
        self.queue.put(("report", text))

    def progress(self, done):
        self.queue.put(("progress", done))

    def stopped(self):
        return self.stop_wish

    def confirm(self, title, text):
        answer = queue.Queue()
        self.queue.put(("confirm", title, text, answer))
        return answer.get()

    # ---- and shown here
    def ask(self, title, text):
        return messagebox.askyesno(title, text, parent=self.root, default="no", icon="question")

    def write(self, text):
        self.text.configure(state="normal")
        if text is None:
            self.text.delete("1.0", "end")
        else:
            self.text.insert("end", text + "\n")
            self.text.see("end")
        self.text.configure(state="disabled")

    def pump(self):
        done = None
        try:
            while True:
                what, *more = self.queue.get_nowait()
                if what == "say":
                    self.status.configure(text=more[0])
                    self.write("> " + more[0])
                elif what == "report":
                    self.write("\n" + more[0].strip("\n"))
                elif what == "progress":
                    done = more[0]
                elif what == "confirm":
                    more[2].put(self.ask(more[0], more[1]))
                elif what == "offer":
                    self.offer, self.offer_text = more
                    if not self.thread:
                        self.refresh()
                elif what == "end":
                    self.end(*more)
        except queue.Empty:
            pass
        if done is not None:
            self.bar.configure(value=1000 * done)
        self.pumping = self.root.after(100, self.pump)

    def end(self, how, text):
        self.thread = None
        for w in self.widgets:
            w.configure(state="normal")
        self.button.configure(text="Update", state="normal")
        self.status.configure(text=text.split("\n")[0][:160])
        if how != "ok":
            self.write("\n" + text)
        self.refresh()
        if how == "problem":
            messagebox.showwarning("ES-lite Updater", text, parent=self.root)

    def save(self):
        try:
            os.makedirs(os.path.dirname(self.settings), exist_ok=True)
            with open(self.settings, "w", encoding="utf-8") as f:
                json.dump({"target": self.target.get().strip(), "source": self.source.get(), "installed": self.installed.get().strip(), "long": self.long.get()}, f, indent=1)
        except OSError:
            pass

    def close(self):
        if self.thread:
            if not messagebox.askyesno("ES-lite Updater", "An update is running. Stop it and close?", parent=self.root):
                return
            self.stop_wish = True
            self.status.configure(text="Stopping ...")
            self.leave()
        else:
            self.leave()

    def leave(self):                                                           # wait until the work container is gone
        if self.thread and self.thread.is_alive():
            self.root.after(200, self.leave)
        else:
            self.root.after_cancel(self.pumping)
            self.root.destroy()


def main():
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except (AttributeError, OSError):
        pass
    root = tk.Tk()
    Window(root)
    root.mainloop()
    return 0
