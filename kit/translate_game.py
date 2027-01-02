"""Translate the player's disc and build the game from a translation pack (build_translate_pack.py makes the pack).

  python/python.exe translate_game.py --disc GAME.cue [--out DIR] [--jobs N] [--json-progress] [--keep-work] [--skip-hash-check]

The pack holds the program as compiled parts without any game code. This script turns the player's own disc into C,
compiles it with the compiler in the pack, links it with those parts and puts the finished game into --out (default:
game/ in the pack). It needs no network and no installed tools. A run that was stopped goes on where it was: finished
objects are kept in work/ until the game is complete.

--json-progress prints one JSON object per line, compact and in UTF-8 as the setup program reads it:
{"event":"phase","phase":...,"pct":0..1,"message":...}, then {"event":"result","ok":true,"exe":...} or
{"event":"error","message":...,"code":...}. The messages are written for the player and name the time left. An error can
also have "details" for a report, such as the hashes of a wrong disc; without --json-progress they are a second line.
Exit status: 0 done, 1 failed, 2 wrong use or damaged pack, 3 wrong disc, 4 not enough disk space.

Shared by the ports (psx-port-common, MIT). Standard library only.
"""
import argparse
import concurrent.futures
import contextlib
import hashlib
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

NEED_BYTES = 1 << 30  # objects, compiler output and the finished game; the disc copy comes on top
PHASES = {"translate": (0.00, 0.10), "compile": (0.10, 0.60), "link": (0.60, 0.95), "finish": (0.95, 1.00)}
LINK_SHARE = 1.7  # linking takes this much of the compile time (measured: 1.57 to 1.81 with 1, 3, 7 and 15 jobs)
LINK_GUESS = 25   # seconds, when a continued run compiled nothing to measure
LOW_PRIORITY = 0x4000 if os.name == "nt" else 0  # BELOW_NORMAL_PRIORITY_CLASS: the PC stays usable


class Failed(Exception):
    """details: for a report. The setup window shows the message only."""
    def __init__(self, message, code=1, details=None):
        super().__init__(message)
        self.code, self.details = code, details


NO_MEMORY = "there is not enough free memory. Close other programs, then try again."
NO_MEMORY_WORDS = ("bad_alloc", "bad allocation", "out of memory", "not enough memory", "paging file is too small",
                   "insufficient system resources", "memoryerror")
NO_MEMORY_EXITS = (0xE0000008, 0xC0000017, 0xC000012D)  # LLVM, and Windows when it cannot give more
NO_MEMORY_ERRORS = (8, 14, 1450, 1455)  # the same as Windows error numbers


def no_memory(code, text):
    """Did a program that failed run out of memory?"""
    return code & 0xFFFFFFFF in NO_MEMORY_EXITS or any(word in text.lower() for word in NO_MEMORY_WORDS)


def time_left(seconds):
    if seconds < 8:
        return "Almost done."
    if seconds < 55:
        return f"About {5 * round(seconds / 5)} seconds left."
    minutes = round(seconds / 60)
    return "About 1 minute left." if minutes <= 1 else f"About {minutes} minutes left."


def link_time(compile_seconds):
    return max(compile_seconds * LINK_SHARE, 5)


def compile_left(gone, fresh, running, done, total):
    """Seconds left of compiling and linking, or None while it is too early to say. `fresh` of the `total` bytes were compiled
    in `gone` seconds and `done` exist; files that compile right now (`running`) count half."""
    if fresh <= total * 0.15:
        return None
    whole = gone * total / (fresh + running / 2)
    return whole * max(1 - (done + running / 2) / total, 0) + link_time(whole)


def link_left(gone, part, expected):
    """Seconds left of a link that runs for `gone` seconds and shows `part` (0..1) of its results. The first results are the
    slow ones, so the clock counts at first and the results from the middle on. Never 0: only the end is the end."""
    trust = min(1.0, 2 * part)
    seen = gone / (0.15 + 0.8 * part) - gone
    return max((expected - gone) * (1 - trust) + seen * trust, gone * (0.05 + 0.45 * (1 - part)))


class Progress:
    def __init__(self, as_json):
        self.as_json, self.shown = as_json, None

    def left(self, seconds):
        """The time left to show. It does not go up, unless the old value was far too low."""
        if self.shown is None or seconds < self.shown or seconds > 1.5 * self.shown + 10:
            self.shown = seconds
        return self.shown

    def _emit(self, **event):
        # The setup program reads one line, without spaces after the colons and without escapes.
        if self.as_json:
            event = {k: " ".join(v.split()) if k == "message" else v for k, v in event.items()}
            print(json.dumps(event, separators=(",", ":"), ensure_ascii=False), flush=True)
        else:
            print(event["message"], flush=True)

    def phase(self, name, part, message):
        lo, hi = PHASES[name]
        self._emit(event="phase", phase=name, pct=round(lo + (hi - lo) * min(max(part, 0.0), 1.0), 4), message=message)

    def result(self, **fields):
        self._emit(event="result", ok=True, message=f"Done: {fields['exe']}", **fields)

    def error(self, message, code, details=None):
        more = {"details": details} if details else {}
        self._emit(event="error", message=message[:1].upper() + message[1:], code=code, **more)
        if details and not self.as_json:
            print(f"Details: {details}", flush=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def load_pack(root):
    try:
        pack = json.loads((root / "engine" / "pack.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise Failed(f"the pack is damaged: engine/pack.json: {exc}", 2)
    if pack.get("format") != 1:
        raise Failed(f"this script does not know pack format {pack.get('format')}", 2)
    for name, want in pack["files"].items():
        path = root / name
        if not path.is_file() or sha256(path) != want:
            raise Failed(f"the pack is damaged: {name} is missing or changed. Unpack the download again.", 2)
    return pack


def child_env(root):
    # Nothing of the player's own toolchains may leak in: clang reads these.
    drop = {"CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "CCC_OVERRIDE_OPTIONS"}
    env = {k: v for k, v in os.environ.items() if k.upper() not in drop and not k.upper().startswith("PYTHON")}
    env["PATH"] = str(root / "compiler" / "bin") + os.pathsep + env.get("PATH", "")
    env["PYTHONUTF8"] = "1"
    return env


def run(cmd, root, what, cwd=None):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, env=child_env(root), capture_output=True, text=True,
                       encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL, creationflags=LOW_PRIORITY)
    if r.returncode:
        tail = (r.stderr or r.stdout).strip()[-1500:]
        if no_memory(r.returncode, r.stderr + r.stdout):
            raise Failed(NO_MEMORY, details=f"{what} failed (exit {r.returncode}):\n{tail}")
        raise Failed(f"{what} failed (exit {r.returncode}):\n{tail}", 4 if "no space left" in tail.lower() else 1)
    return r


def translate(root, pack, disc, skip_hash, progress):
    """Disc -> C, with the framework's own command line tool (it also checks the disc)."""
    project = root / "translate"
    cmd = [sys.executable, project / "psxrecomp" / "psxrecomp_cli.py", "generate", "--config", project / "game.toml",
           "--project-root", project, "--disc", disc, "--no-toolchain-download", "--json-progress"]
    if skip_hash:
        cmd.append("--skip-hash-check")
    progress.phase("translate", 0, "Reading your disc.")
    p = subprocess.Popen([str(c) for c in cmd], cwd=project, env=child_env(root), stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, text=True, encoding="utf-8",
                         errors="replace", creationflags=LOW_PRIORITY)
    error, tail = None, []
    for line in p.stdout:
        tail = (tail + [line.rstrip()])[-15:]
        try:
            event = json.loads(line)
        except ValueError:
            continue
        if event.get("event") == "phase":
            progress.phase("translate", float(event.get("pct") or 0), "Reading your disc.")
        elif event.get("event") == "error":
            error = event.get("message")
    p.stdout.close()
    code = p.wait()
    if code == 3:
        raise Failed("this is not the disc that this version needs. Use an image of your own disc, in the release that "
                     "the README names.", 3, error or "\n".join(tail[-1:]))
    if code and no_memory(code, "\n".join(tail)):
        raise Failed(NO_MEMORY, details=error or f"exit {code}")
    if code:
        raise Failed(error or "the translation failed:\n" + "\n".join(tail))
    sources = sorted((project / "generated").glob(pack["game"]["full_glob"]), key=lambda f: f.name)
    dispatch = project / "generated" / pack["game"]["dispatch"]
    if not sources or not dispatch.is_file():
        raise Failed("the translation wrote no game code")
    return sources, dispatch


def job_count(asked):
    return asked if asked > 0 else max(1, (os.cpu_count() or 2) - 1)


def compile_all(root, pack, sources, work, jobs, progress):
    """C -> objects. An object whose stamp names the same source, headers and flags is kept from an earlier run.
    Returns the objects and the seconds that compiling everything takes here (None when nothing was compiled)."""
    engine, objects = root / "engine", work / "obj"
    objects.mkdir(parents=True, exist_ok=True)
    decls = hashlib.sha256()
    for header in sorted((root / "translate" / "generated").glob("*.h")):
        decls.update(header.read_bytes())
    base = hashlib.sha256((json.dumps(pack["compile"]) + pack["version"] + decls.hexdigest()).encode()).hexdigest()
    clang, done, lock = root / "compiler" / "bin" / "clang.exe", [0], threading.Lock()
    total = sum(f.stat().st_size for f in sources)
    stop, began, fresh, running = threading.Event(), time.monotonic(), [0], [0]

    def one(source):
        if stop.is_set():
            return
        obj = objects / (source.name + ".obj")
        stamp, want = objects / (source.name + ".stamp"), base + sha256(source)
        kept = obj.is_file() and stamp.is_file() and stamp.read_text(encoding="utf-8") == want
        size = source.stat().st_size
        if not kept:
            with lock:
                running[0] += size
            part = obj.with_suffix(".part")
            try:
                run([clang, *pack["compile"], "-c", source, "-o", part], root, f"compiling {source.name}", cwd=engine)
            except BaseException:
                stop.set()
                raise
            os.replace(part, obj)
            stamp.write_text(want, encoding="utf-8")
        with lock:
            done[0] += size
            fresh[0] += 0 if kept else size
            running[0] -= 0 if kept else size
            text = f"Translating the game code: {100 * done[0] // total}%."
            left = compile_left(time.monotonic() - began, fresh[0], running[0], done[0], total)
            if left is not None:
                text += " " + time_left(progress.left(left))
            progress.phase("compile", done[0] / total, text)

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        waiting = [pool.submit(one, f) for f in sorted(sources, key=lambda f: -f.stat().st_size)]
        for f in waiting:
            f.result()
    seconds = (time.monotonic() - began) * total / fresh[0] if fresh[0] > total * 0.15 else None
    return {f: objects / (f.name + ".obj") for f in sources}, seconds


@contextlib.contextmanager
def watching(progress, name, measure, expected, text):
    """Progress of a step that prints none. measure() gives the part of its results that exists, 0..1."""
    ended, began = threading.Event(), time.monotonic()

    def watch():
        bar = 0.0
        while not ended.wait(1):
            gone = time.monotonic() - began
            left = progress.left(link_left(gone, measure(), expected))
            bar = max(bar, gone / (gone + left))
            progress.phase(name, bar, f"{text} {time_left(left)}")

    progress.phase(name, 0, f"{text} {time_left(progress.left(expected))}")
    thread = threading.Thread(target=watch, daemon=True)
    thread.start()
    try:
        yield
    finally:
        ended.set()
        thread.join()


def link(root, pack, full, dispatch, work, jobs, expected, progress):
    """Final link. The precompiled results in engine/cache are copied, so the pack itself never holds game code."""
    cache = work / "cache"
    shutil.rmtree(cache, ignore_errors=True)
    cache.mkdir(parents=True)
    for entry in (root / "engine" / "cache").iterdir():
        shutil.copyfile(entry, cache / entry.name)  # a new file date, or the linker drops old entries
    inputs = []
    for item in pack["link"]["inputs"]:
        if item == "@game-full":
            inputs += full
        elif item == "@game-dispatch":
            inputs.append(dispatch)
        elif item.startswith("-"):
            inputs.append(item)
        else:
            inputs.append(root / "engine" / item)
    response, exe = work / "link.rsp", work / pack["exe"]
    response.write_text("\n".join('"' + str(i).replace("\\", "/") + '"' for i in inputs), encoding="utf-8")
    shipped = len(list(cache.iterdir()))

    def linked():
        return min(1.0, (len(list(cache.iterdir())) - shipped) / (len(full) + 1))

    with watching(progress, "link", linked, expected, "Putting the game together."):
        run([root / "compiler" / "bin" / "clang++.exe", *pack["link"]["flags"], f"-Wl,--thinlto-cache-dir={cache}",
             f"-Wl,--thinlto-jobs={jobs}", "@" + str(response), "-o", exe], root, "linking the game", cwd=root / "engine")
    return exe


def finish(root, pack, exe, out, progress):
    """Stage the files beside the program; the program itself goes last, so a half finished folder never starts."""
    progress.phase("finish", 0, "Almost done.")
    target = out / pack["exe"]
    if target.exists():
        target.unlink()
    shutil.copytree(root / "product", out, dirs_exist_ok=True)
    tools = out / "overlay_toolchain"
    if tools.is_dir():
        shutil.copytree(root / "python", tools / "python", dirs_exist_ok=True, ignore=shutil.ignore_patterns("*._pth"))
        (tools / "compiler.txt").write_text(str(root / "compiler" / "bin" / "clang.exe") + "\n", encoding="utf-8")
    shutil.copyfile(exe, out / (pack["exe"] + ".part"))
    os.replace(out / (pack["exe"] + ".part"), target)
    return target


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--jobs", type=int, default=0, help="compilers at a time (default: one less than the processor threads)")
    ap.add_argument("--json-progress", action="store_true")
    ap.add_argument("--keep-work", action="store_true", help="keep the translated C and the objects")
    ap.add_argument("--skip-hash-check", action="store_true")
    a = ap.parse_args()
    root = Path(__file__).resolve().parent
    progress, jobs = Progress(a.json_progress), job_count(a.jobs)
    try:
        pack = load_pack(root)
        disc = a.disc.resolve()
        if not disc.is_file():
            raise Failed(f"no such disc image: {disc}", 3)
        if disc.suffix.lower() == ".chd":
            raise Failed("this download cannot read .chd files yet. Choose the .cue file of your disc image.", 2)
        free = shutil.disk_usage(root).free
        if free < NEED_BYTES + pack["disc_bytes"]:
            raise Failed(f"not enough disk space: {(NEED_BYTES + pack['disc_bytes']) / 1e9:.1f} GB needed, "
                         f"{free / 1e9:.1f} GB free", 4)
        work, out = root / "work", (a.out or root / "game").resolve()
        sources, dispatch = translate(root, pack, disc, a.skip_hash_check, progress)
        objects, seconds = compile_all(root, pack, sources + [dispatch], work, jobs, progress)
        expected = link_time(seconds) if seconds else LINK_GUESS
        exe = link(root, pack, [objects[f] for f in sources], objects[dispatch], work, jobs, expected, progress)
        target = finish(root, pack, exe, out, progress)
        if not a.keep_work:
            shutil.rmtree(work, ignore_errors=True)
            shutil.rmtree(root / "translate" / "generated", ignore_errors=True)
        progress.result(exe=str(target))
        return 0
    except Failed as exc:
        progress.error(str(exc), exc.code, exc.details)
        return exc.code
    except MemoryError:
        progress.error(NO_MEMORY, 1)
        return 1
    except OSError as exc:
        if getattr(exc, "winerror", 0) in NO_MEMORY_ERRORS or exc.errno == 12:
            progress.error(NO_MEMORY, 1, str(exc))
            return 1
        code = 4 if getattr(exc, "winerror", 0) in (39, 112) or exc.errno == 28 else 1
        progress.error(f"{exc}", code)
        return code


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
