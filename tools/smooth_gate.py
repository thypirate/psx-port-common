"""Smooth Motion identity gate: two builds, same savestates, same input: same pictures and same guest state?

Usage (Python 3.11+, from the port's root):
  python -I port-common/tools/smooth_gate.py check --values scripts/smooth_gate.toml --saves <savestate folder> \
      --base <build A>/<Game>.exe --new <build B>/<Game>.exe --out analysis/smooth-gate/<label> [--port 4600]
  ... run     --values ... --saves ... --exe <Game>.exe --out <dir> [--repeat 3] [--scene NAME]
  ... compare <run dir A> <run dir B>

"check" runs every scene of the values file on both builds, one process at a time, and compares. "run" writes one
folder per repeat (<out>/1, <out>/2 ...), "compare" compares two such folders. Exit 0 identical, 1 different,
2 incomplete (an error, a refused savestate, no in-between drawn, another setup): never read 2 as a pass.

A scene is a savestate and a button route. The build starts in a hidden OpenGL window, muted, with pads blocked and
PSX_X_DEBUG_PAUSE=1; PSX_LOAD_SLOT loads the state during the boot, at the same guest point every time. The guest is
paused and stepped to the fixed VBlank --start, where "before" and then the route start (step 0 is the route's first
VBlank). From then on it runs only when told to, one VBlank per step. The savestates are copied first, never loaded in place.

Two halves:
- pictures: one present_shot per step, so game frames and in-betweens alike. The scene module's "pv" reply counts the
  in-betweens it rendered: the report marks each step R (game frame), i (in-between) or - (nothing presented). No in-between: incomplete.
- guest state: the runtime's frame_fingerprint ring from power-on to the last step, one row per VBlank: ordered hashes
  and counts of all main RAM, scratchpad and device-register writes, and the guest cycle count. Also a hash of main
  RAM and scratchpad at three steps, which sees a write that went around the fingerprint.

Why the RAM hash waits (settled): while the guest runs, the debug server also answers in the middle of a frame, and
the frame counter moves before the frame's game code runs. Reading RAM as soon as the counter moved catches the guest
mid-frame. The guest is parked only once the guest cycle count stands still.

Settings are fixed (FIXED below, then the values file's [env], then --env); PSX_* and the port's own variables of the
caller are dropped. The game renders at 4x, the ports' default; --env PSX_INTERNAL_RESOLUTION=1x picks another scale.
Only a scale is taken: to the runtime a bare number means lines, so "2" renders at 1x. Every scene reads the scale back
from the game (video_info) and ends incomplete when it is not the one asked for. The pictures always have the window's
size, whatever the scale. The two builds must have the same game.toml, options and mod files next to the exe: the
report holds their hashes and "compare" refuses to judge runs with another setup. Overlay code is always interpreted,
never taken from the compiled cache next to the exe, because its content changes the timing.

The values file (TOML, kept in the port; this script knows no game):
  scene = "xx_scene"            # mod_cmd name of the scene module (its "pv" reply has "rendered")
  prefix = "XX_"                # the port's own environment variables
  disc = "disc/<game>.cue"      # relative to the port's root; bios defaults to bios/SCPH1001.BIN
  state_tag = "disc1"           # optional: disc tag to drop from the copied savestate names
  [env]                         # settings that make a step always draw the same: Smooth Motion on, governor off
  [[scenes]]
  name = "level1"
  saves = "set1"                # folder under --saves that holds <bios>/state_*_slotNN.pst
  slot = 1                      # NN
  before = "30x(cross*8 none*12) none*60"   # optional: played before step 0, no pictures (skip an opening scene)
  route = "none*10 up*60 up+right*50"   # buttons*VBlanks; its length is the scene's length

Outputs are game output: keep --out in an ignored folder (analysis/).
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import tomllib
from pathlib import Path

QUIET = {
    "SDL_AUDIO_DRIVER": "dummy", "SDL_AUDIODRIVER": "dummy", "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS": "0",
    "SDL_XINPUT_ENABLED": "0", "SDL_JOYSTICK_RAWINPUT": "0", "SDL_JOYSTICK_HIDAPI": "0", "SDL_JOYSTICK_WGI": "0",
    "SDL_DIRECTINPUT_ENABLED": "0", "SDL_JOYSTICK_DIRECTINPUT": "0", "SDL_JOYSTICK_GAMEINPUT": "0",
    # Some pads (a Steam Controller) get past the driver switches: ignore every device but one that does not exist.
    "SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT": "0x0001/0x0001",
}
FIXED = {
    "PSX_DEBUG_SERVER": "1", "PSX_X_DEBUG_PAUSE": "1", "PSX_RENDER_THREAD": "0", "PSX_PRESENT_THREAD": "0",
    "PSX_VSYNC": "0", "PSX_LATE_PRESENT": "0", "PSX_DYNRES": "0", "PSX_INTERNAL_RESOLUTION": "4x",
    "PSX_AA_MODE": "off", "PSX_SUPERSAMPLE": "1", "PSX_LOW_LATENCY_INPUT": "1",
    # An interrupt lands on another instruction in compiled than in interpreted overlay code, and which overlays are
    # compiled depends on what the cache next to the exe has seen. Interpreting all of them makes builds comparable.
    "PSX_OVERLAY_NATIVE_OFF": "1", "PSX_OVERLAY_AUTOCOMPILE_OFF": "1",
    "PSX_REPLAY_RECORD_BOOT": "0",  # its on-screen notice ends by the host's clock: pictures of a restored state differed
}
BITS = {n: i for i, n in enumerate("select l3 r3 start up right down left l2 r2 l1 r1 triangle circle cross square".split())}
COLUMNS = {"wr": "RAM writes in order", "pc": "RAM store PCs", "wc": "RAM write count", "ws": "RAM write sum",
           "mmio": "device writes", "mc": "device write count", "sp": "scratchpad writes", "sc": "scratchpad count",
           "qc": "movie-quiet writes", "cyc": "guest cycles"}
RAM = ((0x80000000, 2 << 20), (0x1F800000, 1024))
SETUP_FILES = ("game.toml", "game_options.toml", "settings.toml", "input.ini", "keybinds.ini")


class GateError(RuntimeError):
    pass


class Game:
    def __init__(self, port, proc):
        self.port, self.proc = port, proc

    def call(self, cmd, timeout=60, **args):
        with socket.create_connection(("127.0.0.1", self.port), timeout=timeout) as s:
            s.sendall((json.dumps({"cmd": cmd, "id": 1, **args}) + "\n").encode())
            buf = bytearray()
            while True:
                chunk = s.recv(1 << 20)
                buf += chunk
                if buf.rstrip().endswith(b"}") or not chunk:
                    try:
                        return json.loads(buf)
                    except json.JSONDecodeError:
                        if not chunk:
                            raise ConnectionError(f"no complete reply to {cmd}") from None

    def ok(self, cmd, **args):
        reply = self.call(cmd, **args)
        if not reply.get("ok"):
            raise GateError(f"{cmd} {args}: {reply}")
        return reply

    def wait(self, pred, seconds, what):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if self.proc.poll() is not None:
                raise GateError(f"the runtime exited ({self.proc.returncode}) while waiting for {what}")
            value = pred()
            if value:
                return value
            time.sleep(0.001)
        raise GateError(f"timed out waiting for {what}")

    def clock(self):
        r = self.ok("irq_exc_stats")
        return r["frame"], r["cycle"]

    def settled(self, frame=None):
        """Wait until the guest is parked at the VBlank gate (its cycle count stands still), at `frame` if given."""
        def still():
            first = self.clock()
            if frame is not None and first[0] < frame:
                return None
            for _ in range(2):
                time.sleep(0.002)
                if self.clock() != first:
                    return None
            return first
        now = self.wait(still, 120, f"the guest to park at frame {frame}")[0]
        if frame is not None and now != frame:
            raise GateError(f"parked at frame {now}, wanted {frame}")
        return now

    def step(self, frame, n=1):
        """n VBlanks on from the parked frame; returns the new parked frame."""
        self.ok("step", frames=n)
        return self.settled(frame + n)

    def scene(self, name, args):
        reply = self.ok("mod_cmd", name=name, args=args).get("reply")
        return json.loads(reply) if isinstance(reply, str) else reply


def sha(data):
    return hashlib.sha256(data).hexdigest()


def settings(values, extra=()):
    """(the runtime's variables, the internal scale they ask for)"""
    env = {**FIXED, **values.get("env", {}), **dict(kv.split("=", 1) for kv in extra)}
    asked = env["PSX_INTERNAL_RESOLUTION"]
    m = re.fullmatch(r"([1-9]\d?)x", asked, re.IGNORECASE)
    if not m:
        raise ValueError(f"PSX_INTERNAL_RESOLUTION={asked}: give a scale such as 4x (a bare number means lines)")
    return env, int(m[1])


def check_scale(video, asked):
    if video["effective_scale"] != asked:
        raise GateError(f"the game renders at {video['effective_scale']}x, not at the {asked}x asked for")


def route_steps(spec):
    out = []
    spec = re.sub(r"(\d+)x\(([^()]*)\)", lambda m: f" {m[2]} " * int(m[1]), spec)
    for part in spec.split():
        names, _, count = part.partition("*")
        word = 0xFFFF
        for name in names.split("+"):
            if name != "none":
                word &= ~(1 << BITS[name])
        out.append((word, int(count)))
    if not out or any(n < 1 for _, n in out):
        raise ValueError(f"bad route {spec!r}")
    return out


def read_values(path):
    v = tomllib.loads(Path(path).read_text(encoding="utf-8"))
    for s in v["scenes"]:
        route_steps(s["route"])
        if "before" in s:
            route_steps(s["before"])
    names = [s["name"] for s in v["scenes"]]
    if len(set(names)) != len(names):
        raise ValueError(f"{path}: scene names must be unique")
    return v


def setup_hashes(exe):
    """What decides the settings and mods of a run, next to the exe."""
    files = [exe.parent / n for n in SETUP_FILES]
    files += [f for d in ("mods", "shaders") for f in sorted((exe.parent / d).rglob("*"))]
    return {f.relative_to(exe.parent).as_posix(): sha(f.read_bytes()) for f in files if f.is_file()}


def check_port(port):
    with socket.socket() as s:
        try:
            s.bind(("127.0.0.1", port))
        except OSError as err:
            raise GateError(f"debug port {port} is in use: {err}") from err


def copy_saves(source, target, tag):
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(source, target)
    if tag:  # a library made with a disc roster names its states *_<tag>_slotNN; a build without one wants *_slotNN
        for f in list(target.rglob(f"*_{tag}_slot*")):
            f.rename(f.with_name(f.name.replace(f"_{tag}_", "_")))


def run_scene(a, values, scene, exe, out):
    fixed, scale = settings(values, a.env)
    out.mkdir(parents=True)
    cards = out / "cards"
    copy_saves(Path(a.saves) / scene.get("saves", ""), cards, values.get("state_tag"))
    check_port(a.port)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PSX_", values["prefix"]))}
    env.update({**QUIET, "PSX_LOAD_SLOT": str(scene["slot"]), **fixed})
    root = Path(a.root).resolve()
    cmd = [str(exe), "--no-launcher", "--hidden-window", "--renderer", "opengl", "--game", "game.toml",
           "--bios", str(root / values.get("bios", "bios/SCPH1001.BIN")), "--disc", str(root / values["disc"]),
           "--debug-port", str(a.port), "--memcard-dir", str(cards)]
    before = route_steps(scene["before"]) if "before" in scene else []
    route = route_steps(scene["route"])
    lead, length = (sum(n for _, n in part) for part in (before, route))
    res = {"scene": scene, "scale": scale, "shots": [], "kinds": "", "ram": {}}
    began = time.monotonic()
    with (out / "runtime.log").open("w") as log:
        proc = subprocess.Popen(cmd, cwd=exe.parent, env=env, stdout=log, stderr=subprocess.STDOUT,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        g = Game(a.port, proc)
        try:
            def up():
                try:
                    return g.call("pause", timeout=5).get("ok")
                except (OSError, ValueError):
                    return False
            g.wait(up, a.boot_timeout, "the debug server")
            frame = g.settled()
            if frame >= a.start:
                raise GateError(f"paused at frame {frame}, after --start {a.start}: raise --start")
            frame = g.step(frame, a.start - frame)
            load = g.ok("savestate_status")
            res["load"] = {k: load.get(k) for k in ("last_ok", "last_op", "last_slot", "generation", "pending")}
            if not load["last_ok"] or load["last_op"] != "load" or load["last_slot"] != scene["slot"]:
                raise GateError(f"savestate slot {scene['slot']} was not loaded: {load}")
            check_scale(g.ok("video_info"), scale)
            g.ok("input_route_clear")
            for word, n in before + route:
                g.ok("input_route_append", frames=n, buttons=word)
            g.ok("input_route_start")
            if lead:
                frame = g.step(frame, lead)
            res["start"] = frame
            drawn = first_drawn = g.scene(values["scene"], "pv")["rendered"]
            shot, seq, staged = out / "shot.png", g.ok("present_shot_seq")["seq"], False
            for step in range(length):
                if not staged:
                    g.ok("present_shot", path=str(shot))
                frame = g.step(frame)
                now = g.scene(values["scene"], "pv")["rendered"]
                done = g.ok("present_shot_seq")["seq"]  # presents run on the guest's thread: final once it is parked
                staged = done == seq
                if staged:  # this VBlank presented nothing; the request stays for the next one
                    res["shots"].append(None)
                    res["kinds"] += "-"
                elif not shot.is_file():
                    raise GateError(f"the picture of step {step} was not written")
                else:
                    res["shots"].append(sha(shot.read_bytes()))
                    res["kinds"] += "i" if now != drawn else "R"
                    shot.replace(out / f"{step:04}.png")
                drawn, seq = now, done
                if step in (length // 3, 2 * length // 3, length - 1):
                    images = [bytes.fromhex(g.ok("read_ram", addr=f"0x{at:08X}", len=size)["hex"]) for at, size in RAM]
                    (out / f"{step:04}.ram").write_bytes(b"".join(images))
                    res["ram"][str(step)] = sha(b"".join(images))
            res["inbetweens"] = drawn - first_drawn
            check_scale(g.ok("video_info"), scale)
            frame = g.step(frame)  # a VBlank's row is written as the next one starts
            rows = g.ok("frame_fingerprint", count=32768)["entries"]
            res["state"] = [[r["frame"]] + [r[c] for c in COLUMNS] for r in rows]
            if [r["frame"] for r in rows if r["frame"] >= a.start] != list(range(a.start, frame + 1)):
                raise GateError("the fingerprint ring has gaps after step 0 (a movie, or no debug history)")
            if not res["inbetweens"]:
                raise GateError("no in-between was drawn: this run proves nothing about Smooth Motion")
            native = g.ok("overlay_loader_status")["dispatch_native"]
            if native:
                raise GateError(f"{native} calls ran compiled overlay code: its timing depends on the cache next to the exe")
        except (GateError, OSError, ValueError, KeyError) as err:
            res["error"] = f"{type(err).__name__}: {err}"
        finally:
            for cmd in ("continue", "quit"):
                try:
                    g.call(cmd, timeout=5)
                except (OSError, ValueError):
                    pass
            try:
                proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                proc.kill()  # the process this run started
                proc.wait()
    shutil.rmtree(cards, ignore_errors=True)
    res["seconds"] = round(time.monotonic() - began, 1)
    return res


def run(a, exe, out):
    values, exe, out = read_values(a.values), Path(exe).resolve(), Path(out).resolve()
    if out.exists() and any(out.iterdir()):
        raise SystemExit(f"{out} is not empty: choose a new folder")
    out.mkdir(parents=True, exist_ok=True)
    report = {"exe": str(exe), "exe_sha256": sha(exe.read_bytes()), "start": a.start,
              "env": settings(values, a.env)[0], "scenes": {}}
    for scene in values["scenes"]:
        if a.scene and scene["name"] not in a.scene:
            continue
        r = run_scene(a, values, scene, exe, out / scene["name"])
        report["scenes"][scene["name"]] = r
        print(f"  {scene['name']}: " + (r.get("error") or f"{r['scale']}x, {len(r['shots']) - r['kinds'].count('-')} pictures, {r['inbetweens']} in-betweens, "
              f"{len(r['state'])} state rows, {len(r['ram'])} RAM images, {r['seconds']} s"), flush=True)
    if not report["scenes"]:
        raise SystemExit("no scene selected")
    report["setup"] = setup_hashes(exe)  # after the runs: a first run writes the default files
    (out / "report.json").write_text(json.dumps(report), encoding="utf-8")
    return 2 if any("error" in r for r in report["scenes"].values()) else 0


def compare_scene(name, x, y):
    """(pictures, state) verdict: 0 same, 1 different, 2 cannot tell."""
    if "error" in x or "error" in y:
        print(f"{name}: INCOMPLETE ({x.get('error')} / {y.get('error')})")
        return 2, 2
    if x["scene"] != y["scene"]:
        print(f"{name}: INCOMPLETE (the two runs used another savestate or route)")
        return 2, 2
    bad = [i for i, (p, q) in enumerate(zip(x["shots"], y["shots"], strict=True)) if p != q]
    pictures = int(bool(bad) or x["kinds"] != y["kinds"])
    n = len(x["shots"])
    none = x["kinds"].count("-")
    print(f"{name}: pictures {n - len(bad)}/{n} steps the same" + (f" ({none} without a present)" if none else "") + f", in-betweens {x['inbetweens']}/{y['inbetweens']}"
          + (f"; first different step {bad[0]} ({x['kinds'][bad[0]]}/{y['kinds'][bad[0]]}): {name}/{bad[0]:04}.png, "
             f"{sum(x['kinds'][i] == 'i' for i in bad)} of {len(bad)} are in-betweens" if bad else "")
          + ("; cadence differs" if x["kinds"] != y["kinds"] else ""))
    # Row F holds everything up to the park at F - 1, so step k (park start + k to start + k + 1) ends in row start + k + 2.
    a, b = ({r[0]: r[1:] for r in s["state"]} for s in (x, y))
    first = next((f for f in sorted(a.keys() | b.keys()) if a.get(f) != b.get(f)), None)
    ram = [s for s in x["ram"] if x["ram"][s] != y["ram"].get(s)]
    text = f"{name}: state {len(a)} rows"
    if first is None:
        text += " the same"
    else:
        p, q = a.get(first), b.get(first)
        what = [t for t, u, v in zip(COLUMNS.values(), p, q) if u != v] if p and q else ["row missing"]
        text += f", first different at frame {first} (step {first - x['start'] - 2}): {', '.join(what)}"
    print(text + f"; RAM images {len(x['ram']) - len(ram)}/{len(x['ram'])} the same"
          + (f", first different at step {ram[0]}" if ram else ""))
    return pictures, int(first is not None or bool(ram))


def compare(dir_a, dir_b):
    a, b = (json.loads((Path(d) / "report.json").read_text(encoding="utf-8")) for d in (dir_a, dir_b))
    setup = sorted(f for f in a["setup"].keys() | b["setup"].keys() if a["setup"].get(f) != b["setup"].get(f))
    if setup or a["env"] != b["env"] or a["start"] != b["start"] or a["scenes"].keys() != b["scenes"].keys():
        print(f"INCOMPLETE: the runs are not comparable (different files next to the exe: {setup}; same variables: "
              f"{a['env'] == b['env']}; same scenes: {a['scenes'].keys() == b['scenes'].keys()})")
        return 2
    verdicts = [compare_scene(name, a["scenes"][name], b["scenes"][name]) for name in a["scenes"]]
    word = {0: "IDENTICAL", 1: "DIFFERENT", 2: "INCOMPLETE"}
    halves = [max(v[i] for v in verdicts) for i in (0, 1)]
    print(f"pictures: {word[halves[0]]}   guest state: {word[halves[1]]}")
    return max(halves)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = p.add_subparsers(dest="op", required=True)
    for op in ("run", "check"):
        r = sub.add_parser(op)
        r.add_argument("--values", required=True, help="the port's values file (TOML)")
        r.add_argument("--saves", required=True, help="savestate library (copied, never written)")
        r.add_argument("--out", required=True, help="new folder for pictures and reports (ignored by Git)")
        r.add_argument("--root", default=".", help="the port's root: disc/ and bios/ (default: current folder)")
        r.add_argument("--scene", action="append", help="only this scene (repeatable)")
        r.add_argument("--env", action="append", default=[],
                       help="K=V on top of the fixed settings, e.g. PSX_INTERNAL_RESOLUTION=1x (default 4x)")
        r.add_argument("--port", type=int, default=4590, help="debug port, must be free")
        r.add_argument("--start", type=int, default=120, help="VBlank of step 0, counted from power-on")
        r.add_argument("--boot-timeout", type=int, default=900, help="seconds; a first run compiles the BIOS module")
        if op == "run":
            r.add_argument("--exe", required=True)
            r.add_argument("--repeat", type=int, default=1, help="runs; with 2 or more, each is compared with the first")
        else:
            r.add_argument("--base", required=True)
            r.add_argument("--new", required=True)
    c = sub.add_parser("compare")
    c.add_argument("a")
    c.add_argument("b")
    a = p.parse_args()
    if a.op == "compare":
        return compare(a.a, a.b)
    try:
        settings(read_values(a.values), a.env)
    except ValueError as err:
        p.error(str(err))  # exit 2
    jobs = ([(str(i), a.exe) for i in range(1, a.repeat + 1)] if a.op == "run" else
            [("base", a.base), ("new", a.new)])
    began, code = time.monotonic(), 0
    for label, exe in jobs:
        print(f"[{label}] {exe}", flush=True)
        code = max(code, run(a, exe, Path(a.out) / label))
        if label != jobs[0][0]:
            code = max(code, compare(Path(a.out) / jobs[0][0], Path(a.out) / label))
    print(f"exit {code}, {time.monotonic() - began:.0f} s")
    return code


if __name__ == "__main__":
    sys.exit(main())
