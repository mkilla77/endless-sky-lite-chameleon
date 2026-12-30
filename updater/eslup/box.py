"""The updater's own Docker container. It never touches another one, and it is removed at the end."""
import os, subprocess, threading, uuid
from .project import BIN, IMAGE, PROJECT, UPDATER, Problem, Stopped

HIDE = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def docker(*a, timeout=60):
    try:
        return subprocess.run(["docker", *a], capture_output=True, text=True, encoding="utf-8", errors="replace", creationflags=HIDE, timeout=timeout)
    except FileNotFoundError:
        raise Problem("Docker Desktop is not installed. The conversion needs it.")
    except subprocess.TimeoutExpired:
        raise Problem("Docker does not answer. Please restart Docker Desktop and try again.")


def ready():
    r = docker("version", "--format", "{{.Server.Version}}", timeout=30)
    if r.returncode:
        raise Problem("Docker Desktop is not running. Please start it, wait until it says \"running\", and try again.")
    if docker("image", "inspect", IMAGE, "--format", "ok").returncode:
        raise Problem("The Docker image \"%s\" is missing. It can be built again with:  docker build -t %s \"%s\"" % (IMAGE, IMAGE, os.path.join(PROJECT, "docker")))


def mount(source, target, write=False):
    if "," in source:
        raise Problem("The folder name must not contain a comma: %s" % source)
    return ["--mount", "type=bind,source=%s,target=%s%s" % (source, target, "" if write else ",readonly")]


class Box:
    def __init__(self, release, out, stop=lambda: False, cpus=None):
        self.stop, self.log = stop, open(os.path.join(out, "log.txt"), "a", encoding="utf-8")
        self.lock = threading.Lock()
        self.name = "eslite-updater-" + uuid.uuid4().hex[:8]
        n = cpus or max(2, (os.cpu_count() or 4) * 3 // 4)
        r = docker("run", "-d", "--rm", "--init", "--name", self.name, "--cpus", str(n), *mount(PROJECT, "/work"), *mount(UPDATER, "/upd"), *mount(release, "/rel"),
                   *mount(out, "/out", True), IMAGE, "sleep", "14400", timeout=120)
        if r.returncode:
            raise Problem("Docker could not start the work container: " + r.stderr.strip()[-300:])

    def write(self, text):
        with self.lock:
            self.log.write(text)
            self.log.flush()

    def run(self, *command, what="The conversion", check=True):
        """Runs one command in the container; stops it when the user wants to stop. Returns (exit code, output)."""
        if self.stop():
            raise Stopped()
        self.write("\n$ %s\n" % " ".join(command))
        p = subprocess.Popen(["docker", "exec", self.name, *command], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=HIDE)
        out = []
        t = threading.Thread(target=lambda: out.append(p.stdout.read().decode("utf-8", "replace")), daemon=True)
        t.start()
        while p.poll() is None:
            t.join(0.2)
            if self.stop():
                p.kill()
                raise Stopped()
        t.join(5)
        text = "".join(out)
        self.write(text)
        if check and p.returncode:
            raise Problem("%s failed.\n%s" % (what, "\n".join(text.strip().splitlines()[-8:])))
        return p.returncode, text

    def close(self):
        docker("rm", "-f", self.name, timeout=60)
        self.log.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def build_tools(stop=lambda: False):
    """Our release checker, the picture converter and the emulator, made from the project's sources (about a minute)."""
    os.makedirs(BIN, exist_ok=True)
    name = "eslite-updater-" + uuid.uuid4().hex[:8]
    p = subprocess.Popen(["docker", "run", "--rm", "--init", "--name", name, "--cpus", str(max(2, (os.cpu_count() or 4) * 3 // 4)), *mount(PROJECT, "/work"), *mount(UPDATER, "/upd"),
                          *mount(BIN, "/out", True), IMAGE, "bash", "/upd/box/buildcheck.sh", str(os.cpu_count() or 4)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=HIDE)
    out = []
    t = threading.Thread(target=lambda: out.append(p.stdout.read().decode("utf-8", "replace")), daemon=True)
    t.start()
    while p.poll() is None:
        t.join(0.2)
        if stop():
            docker("rm", "-f", name)
            raise Stopped()
    t.join(5)
    if p.returncode:
        raise Problem("The updater's tools could not be built:\n" + "".join(out)[-600:])
