"""Boot smoke test for a PSXRecomp build: launch the runtime headless and muted, watch it over the debug server.

Usage (python3, or python where python3 is a store stub):
  python3 smoke_boot.py --exe <runtime> --disc <game.cue> --bios <bios.bin> \
      [--watch state=0x80xxxxxx:4 ...] [--expect state=4 ...] [--expect-final state=4 ...] \
      [--press 1200:0xFFF7 ...] [--every-frames 600 | --interval 10] [--until-frame 24000] [--seconds 90] \
      [--max-seconds 600] [--stall-seconds 20] [--quit-wait 15] [--port 0] [--out analysis/smoke] \
      [--env PSX_BIOS_HLE=0 ...] [--arg EXTRA_RUNTIME_ARG ...] [--log-grep TEXT ...] [--clean-quit] [--strict]

Starts the runtime with --headless --no-launcher --bios --disc --debug-port (flags of the PSXRecomp runtime at the
time of writing; check yours), with SDL's dummy audio driver, external controllers blocked and PSX_DEBUG_SERVER=1
(Release builds open the debug server only with it). It records a sample (frame counter, the --watch words
(little-endian, size 1/2/4) and a screenshot) every --interval seconds, or every --every-frames game frames. Headless
runs are not paced to real time, so seconds mean a different game time on every machine: prefer --every-frames and
--until-frame. --press FRAME:BUTTONS[:HOLD] presses a pad when the game reaches that frame (PS1 inverted mask,
0 = pressed: Start 0xFFF7, Cross 0xBFFF, Circle 0xDFFF; HOLD frames, default 2). At the end it sends "quit" and reads
the runtime's psx_last_run_report.json from the executable's folder (the runtime's working directory).

The verdict has two parts, both printed and written to <out>/result.json:
- Liveness: the runtime stayed up until the run ended, the sampled frame counter increased, the runtime exited with
  code 0 after "quit" without being terminated, it quit cleanly over TCP (when the run report says so), and the run
  report is not a stale one left by an earlier run (a missing report is allowed; it is named in the result).
- Goal: --until-frame was reached (reaching --seconds first is a FAIL: the frame is a goal, --seconds the safety
  limit; leave --until-frame out for a time-only run; a frame counter that stops moving for --stall-seconds, default
  20, ends the run early as "stalled" instead of waiting out --seconds), every --press was sent and accepted (a reply without
  "ok": true is a rejected press), every --expect NAME=VALUE held for --consecutive samples in a row (default 2;
  one sighting is not enough, a double-buffer pointer passes that), and every --expect-final NAME=VALUE held in the
  last --consecutive samples. The output gives each expect's first matching streak and the age of the last
  sample at stop time. A deadline does not add a sample. Watch names must be unique and cannot be t, frame or shot.
  An expect may compare (NAME>=VALUE, NAME<=VALUE, NAME!=VALUE) and may join conditions with commas that must all
  hold in the same sample: --expect "step=22,count>=20" (a start-up sequence that is over and a loop that has run).
  With --max-seconds, --seconds is the shortest run: if an --expect is not met by then (a slow, loaded PC runs fewer
  game frames per second), the run goes on until every --expect is met, up to --max-seconds.
PASS (exit 0) needs every check of both parts. A run with no goal checks passes on liveness alone and says so: that
proves the runtime runs, not that it reached gameplay. --clean-quit also requires a fresh run report and a clean TCP
quit. --strict (release smoke tests) requires those and at least one --expect-final.

result.json names the completion reason (until_frame, deadline, stalled, runtime_exited, no_debug_server,
no_frame_number),
the last sampled frame, the exit code, whether the runtime had to be terminated, the rejected presses and the run
report's freshness (fresh, stale, missing, invalid). --log-grep TEXT copies matching runtime.log lines into it (the
BIOS path a run took, say).

After "quit" the runtime gets --quit-wait seconds (default 15) to exit before it is terminated. On a loaded PC (a test
build at low priority beside other builds) a healthy runtime can take well over 15 s to exit: raise it there.

The frame number comes from the "frame" command ("ping" may be answered by an I/O thread without one). A "quit" reply
of "emu busy or frozen" is normal on some versions; the run report's exit_origin decides whether the quit was clean.

Find the watch addresses yourself (a game-state variable in the main loop, confirmed by watching it change); this
script contains no game data. Never point --out at a committed folder: screenshots and logs are game output.
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import time
from pathlib import Path

# Test runs make no sound (SDL3 reads SDL_AUDIO_DRIVER, SDL2 SDL_AUDIODRIVER) and take no input from pads that
# happen to be connected (a background pad otherwise feeds input into hidden or headless runs on some systems).
QUIET = {
    "SDL_AUDIO_DRIVER": "dummy", "SDL_AUDIODRIVER": "dummy",
    "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS": "0", "SDL_XINPUT_ENABLED": "0", "SDL_JOYSTICK_RAWINPUT": "0",
    "SDL_JOYSTICK_HIDAPI": "0", "SDL_JOYSTICK_WGI": "0", "SDL_DIRECTINPUT_ENABLED": "0",
    "SDL_JOYSTICK_DIRECTINPUT": "0", "SDL_JOYSTICK_GAMEINPUT": "0",
    # Some pads (a Steam Controller) get past the driver switches: ignore every device but one that does not exist.
    "SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT": "0x0001/0x0001",
}


class Client:
    """One JSON command per connection, as the PSXRecomp debug server expects."""

    def __init__(self, port):
        self.port = port
        self.next_id = 1
        socket.create_connection(("127.0.0.1", port), timeout=5).close()  # reachability probe

    def call(self, cmd, timeout=15, **args):
        req = {"cmd": cmd, "id": self.next_id, **args}
        self.next_id += 1
        with socket.create_connection(("127.0.0.1", self.port), timeout=timeout) as sock:
            sock.sendall((json.dumps(req) + "\n").encode())
            buf = b""
            while True:
                chunk = sock.recv(65536)
                buf += chunk
                # Try the whole buffer first: some replies span several lines, and one line of them can be valid
                # JSON on its own without being the reply.
                whole = buf.strip()
                if whole.startswith(b"{"):
                    try:
                        return json.loads(whole)
                    except json.JSONDecodeError:
                        pass
                first = whole.split(b"\n", 1)[0].strip()
                if first.startswith(b"{") and first.endswith(b"}") and b"\n" in whole:
                    try:
                        return json.loads(first)  # one-line reply followed by unsolicited lines
                    except json.JSONDecodeError:
                        pass
                if not chunk:
                    raise ConnectionError(f"no complete reply to {cmd}: {buf[:200]!r}")


def read_le(client, addr, size):
    r = client.call("read_ram", addr=f"0x{addr:08X}", len=size)
    hexdata = r.get("hex") or r.get("data") or ""
    return int.from_bytes(bytes.fromhex(hexdata[: size * 2]), "little") if hexdata else None


def parse_watch(spec):
    try:
        name, rest = spec.split("=", 1)
        addr, size = (rest.split(":", 1) + ["4"])[:2]
        size = int(size, 0)
        if size not in (1, 2, 4):
            raise ValueError("size must be 1, 2 or 4")
        return name, (int(addr, 0), size)
    except ValueError as e:
        raise argparse.ArgumentTypeError(f"--watch {spec!r}: expected NAME=ADDR[:SIZE] ({e})")


OPS = {">=": lambda a, b: a >= b, "<=": lambda a, b: a <= b, "!=": lambda a, b: a != b,
       "==": lambda a, b: a == b}


def parse_expect(spec):
    """NAME=VALUE, or NAME>=VALUE / <= / != ; several joined by commas must all hold in the same sample.

    Returns (label, [(name, op, value), ...]); a single NAME=VALUE is labelled NAME==VALUE as before."""
    conds = []
    try:
        for part in spec.split(","):
            for op in (">=", "<=", "!=", "==", "="):
                if op in part:
                    name, value = part.split(op, 1)
                    conds.append((name.strip(), "==" if op == "=" else op, int(value.strip(), 0)))
                    break
            else:
                raise ValueError
    except ValueError:
        raise argparse.ArgumentTypeError(f"--expect {spec!r}: expected NAME=VALUE (or >=, <=, !=; join with commas)")
    return "&".join(f"{n}{op}{v:#x}" for n, op, v in conds), conds


def holds(sample, conds):
    return all(isinstance(sample.get(n), int) and OPS[op](sample[n], v) for n, op, v in conds)


def parse_press(spec):
    try:
        parts = [int(x, 0) for x in spec.split(":")]
        if len(parts) not in (2, 3):
            raise ValueError
        return (parts + [2])[:3]  # frame, buttons, hold
    except ValueError:
        raise argparse.ArgumentTypeError(f"--press {spec!r}: expected FRAME:BUTTONS[:HOLD], e.g. 1200:0xFFF7")


def current_frame(client):
    """The game frame, or None if this runtime reports none."""
    for cmd in ("frame", "ping"):
        try:
            f = client.call(cmd).get("frame")
        except (OSError, ConnectionError, ValueError):
            continue
        if isinstance(f, int):
            return f
    return None


def report_snapshot(path):
    """Keep the bytes too so a rewritten report on a coarse timestamp filesystem can still be recognized."""
    try:
        stat = path.stat()
        return stat.st_ino, stat.st_mtime_ns, path.read_bytes()
    except FileNotFoundError:
        return None


def connect(port, proc, deadline):
    while time.time() < deadline:
        if proc.poll() is not None:
            return None
        try:
            return Client(port)
        except OSError:
            time.sleep(0.5)
    return None


def free_port():
    """A loopback port nobody listens on now, chosen by the OS (bind to port 0).

    The runtime may bind its debug port exclusively (SO_EXCLUSIVEADDRUSE on Windows): on an occupied port its
    server does not start, and a client on that port talks to whatever holds it. A fixed default met another
    session's game on one project and failed a post-push test build.
    """
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def port_in_use(port):
    try:
        socket.create_connection(("127.0.0.1", port), timeout=1).close()
        return True
    except OSError:
        return False


class EarlyStop(Exception):
    """The run cannot go on; the message is the completion reason."""


def stop(proc, quit_wait=15):
    """Wait for the runtime to exit after "quit"; terminate it only if it does not. True when it had to be stopped."""
    try:
        proc.wait(timeout=quit_wait)
        return False
    except subprocess.TimeoutExpired:
        proc.terminate()  # only the process this script started
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        return True


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", type=Path, required=True, help="the recompiled runtime executable")
    ap.add_argument("--disc", type=Path, required=True, help="the user's disc (.cue)")
    ap.add_argument("--bios", type=Path, required=True, help="the user's BIOS file")
    ap.add_argument("--seconds", type=float, default=90, help="wall-clock limit for the run")
    ap.add_argument("--max-seconds", type=float, default=0,
                    help="with --expect: if one is not met after --seconds, go on until all are, up to this many "
                         "seconds (a loaded PC runs fewer game frames per second); 0, or less than --seconds, = end at "
                         "--seconds")
    ap.add_argument("--stall-seconds", type=float, default=20,
                    help="end the run as 'stalled' (a FAIL) when the frame counter has not moved for this long; "
                         "0 = wait out --seconds")
    ap.add_argument("--interval", type=float, default=10, help="seconds between samples")
    ap.add_argument("--every-frames", type=int, default=0, help="sample every N game frames instead of by time")
    ap.add_argument("--until-frame", type=int, default=0,
                    help="end the run at this game frame; it must be reached before --seconds runs out")
    ap.add_argument("--press", type=parse_press, action="append", default=[], metavar="FRAME:BUTTONS[:HOLD]")
    ap.add_argument("--port", type=int, default=0,
                    help="debug port; 0 (default) picks a free one, so a game already on a fixed port is never involved")
    ap.add_argument("--out", type=Path, default=Path("analysis/smoke"), help="output folder (gitignored)")
    ap.add_argument("--watch", type=parse_watch, action="append", default=[], metavar="NAME=ADDR[:SIZE]")
    ap.add_argument("--expect", type=parse_expect, action="append", default=[], metavar="NAME=VALUE")
    ap.add_argument("--expect-final", type=parse_expect, action="append", default=[], metavar="NAME=VALUE")
    ap.add_argument("--consecutive", type=int, default=2, help="samples in a row an expected value must hold")
    ap.add_argument("--env", action="append", default=[], metavar="K=V",
                    help="extra runtime environment, e.g. PSX_BIOS_HLE=0 for the full LLE BIOS boot")
    ap.add_argument("--arg", action="append", default=[], metavar="ARG", help="extra runtime argument")
    ap.add_argument("--no-screenshots", action="store_true")
    ap.add_argument("--quit-wait", type=float, default=15,
                    help="seconds the runtime gets to exit after quit before it is terminated (default %(default)s)")
    ap.add_argument("--log-grep", action="append", default=[], metavar="TEXT",
                    help="copy the runtime.log lines that hold TEXT into the result")
    ap.add_argument("--clean-quit", action="store_true",
                    help="also require a fresh run report and a clean TCP quit")
    ap.add_argument("--strict", action="store_true",
                    help="release smoke test: --clean-quit and at least one --expect-final")
    a = ap.parse_args(argv)

    watch = dict(a.watch)
    if len(watch) != len(a.watch):
        ap.error("each --watch name must be unique")
    if any(not name.strip() or name in {"frame", "shot", "t"} for name in watch):
        ap.error("--watch needs a nonempty name other than frame, shot or t")
    for _, conds in a.expect + a.expect_final:
        for name, _, _ in conds:
            if name not in watch:
                ap.error(f"--expect {name}=... needs a matching --watch {name}=ADDR[:SIZE]")
    if a.max_seconds and not a.expect:
        ap.error("--max-seconds needs an --expect: it extends the run until the expects are met")
    if a.strict and not a.expect_final:
        ap.error("--strict needs at least one --expect-final NAME=VALUE: a release smoke test must prove the state "
                 "it ends in")
    for p in (a.exe, a.disc, a.bios):
        if not p.exists():
            ap.error(f"{p} does not exist")
    if a.port == 0:
        a.port = free_port()
    elif port_in_use(a.port):
        ap.error(f"port {a.port} already answers: another runtime (maybe a stale run or another agent) owns it; "
                 "pick another --port rather than killing processes you did not start")

    print(f"debug port {a.port}")
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    exe = a.exe.resolve()
    cmd = [str(exe), "--headless", "--no-launcher", "--bios", str(a.bios.resolve()),
           "--disc", str(a.disc.resolve()), "--debug-port", str(a.port), *a.arg]
    env = {**os.environ, **QUIET, "PSX_DEBUG_SERVER": "1"}
    for kv in a.env:
        k, _, v = kv.partition("=")
        env[k] = v
    report = exe.parent / "psx_last_run_report.json"
    previous = report_snapshot(report)
    log = (out / "runtime.log").open("w")
    proc = subprocess.Popen(cmd, cwd=exe.parent, stdout=log, stderr=subprocess.STDOUT, env=env)
    samples, presses, rejected = [], sorted(a.press), []
    completion, last_frame, forced, client = None, None, False, None
    last_sample_at = None
    n = max(1, a.consecutive)
    expectations = dict(a.expect)
    first = dict.fromkeys(expectations)
    streak = dict.fromkeys(expectations, 0)
    try:
        client = connect(a.port, proc, time.time() + 30)
        if client is None:
            print("FAIL: debug server never answered (Release build without PSX_DEBUG_SERVER=1? wrong flags?)",
                  file=sys.stderr)
            raise EarlyStop("no_debug_server")
        try:
            print("bios_info:", json.dumps(client.call("bios_info"))[:300])
        except (OSError, ConnectionError) as e:
            print("bios_info unavailable:", e)
        if (presses or a.every_frames or a.until_frame) and current_frame(client) is None:
            print("FAIL: this runtime reports no frame number; --press/--every-frames/--until-frame need one",
                  file=sys.stderr)
            raise EarlyStop("no_frame_number")
        start = time.time()
        next_t, next_f = start, 0
        moved_at, moved_frame = start, None
        extended = False
        while True:
            now = time.time()
            if now - start >= a.seconds:
                unmet = [label for label, index in first.items() if index is None]
                if not a.max_seconds or not unmet or now - start >= a.max_seconds:
                    completion = "deadline"
                    break
                if not extended:
                    extended = True
                    print(f"{', '.join(unmet)} not met after {a.seconds:.0f}s; watching up to {a.max_seconds:.0f}s")
            if proc.poll() is not None:
                completion = "runtime_exited"
                print(f"FAIL: runtime exited with {proc.returncode} at {now - start:.0f}s")
                break
            frame = current_frame(client)
            if frame is not None:
                last_frame = frame
                if frame != moved_frame:
                    moved_at, moved_frame = now, frame
                elif a.stall_seconds and now - moved_at >= a.stall_seconds:
                    completion = "stalled"
                    print(f"FAIL: frame counter stuck at {frame} for {now - moved_at:.0f}s; ending the run")
                    break
            while presses and frame is not None and frame >= presses[0][0]:
                at, buttons, hold = presses.pop(0)
                entry = {"press": f"{buttons:#06x}", "asked": at, "frame": frame}
                try:
                    r = client.call("press", buttons=buttons, frames=hold)
                    entry["ok"] = r.get("ok")
                    if r.get("error"):
                        entry["error"] = r.get("error")
                except (OSError, ConnectionError, ValueError) as e:
                    entry["ok"], entry["error"] = None, str(e)
                if entry["ok"] is not True:
                    rejected.append(entry)
                print(json.dumps(entry))
            due = frame >= next_f if a.every_frames and frame is not None else (not a.every_frames and now >= next_t)
            done = bool(a.until_frame) and frame is not None and frame >= a.until_frame
            if due or done:
                row = {"t": round(now - start, 1), "frame": frame}
                row.update({k: read_le(client, addr, n) for k, (addr, n) in watch.items()})
                if not a.no_screenshots:
                    shot = out / f"sample_{len(samples):03d}.png"
                    row["shot"] = client.call("screenshot_file", path=str(shot)).get("ok")
                samples.append(row)
                last_sample_at = now
                for label, conds in expectations.items():
                    if first[label] is None:
                        streak[label] = streak[label] + 1 if holds(row, conds) else 0
                        if streak[label] == n:
                            first[label] = len(samples) - n
                print(json.dumps(row))
                next_t = now + a.interval
                if a.every_frames and frame is not None:
                    next_f = frame + a.every_frames
            if done:
                completion = "until_frame"
                break
            time.sleep(0.05 if (presses or a.every_frames or a.until_frame) else 0.25)
        try:
            client.call("quit", timeout=5)
        except (OSError, ConnectionError):
            pass
    except EarlyStop as e:  # still judged below, so result.json always exists
        completion = str(e)
        if client is not None:
            try:
                client.call("quit", timeout=5)
            except (OSError, ConnectionError):
                pass
    finally:
        forced = stop(proc, a.quit_wait)
        log.close()
        (out / "samples.json").write_text(json.dumps(samples, indent=1))

    current = report_snapshot(report)
    rep, freshness = {}, "missing"
    if current is not None:
        freshness = "stale"
        if current != previous:
            if out != report.parent:
                (out / report.name).write_bytes(current[2])
            try:
                rep = json.loads(current[2])
                if not isinstance(rep, dict):
                    raise ValueError("expected an object")
                freshness = "fresh"
            except ValueError as e:
                print(f"Invalid runtime report: {e}", file=sys.stderr)
                rep, freshness = {}, "invalid"
    frames = [s["frame"] for s in samples if isinstance(s.get("frame"), int)]

    live = {"stayed_up": completion in ("deadline", "until_frame", "stalled")}
    if completion == "stalled":
        live["frames_kept_advancing"] = False
    if len(frames) >= 2:
        live["frames_advanced"] = frames[-1] > frames[0]
    else:  # no sampled frame numbers: weaker evidence, named as such
        live["frames_advanced(report only)"] = isinstance(rep.get("frame"), int) and rep["frame"] > 0
    live["exit_code_0"] = proc.returncode == 0
    live["exited_without_terminate"] = not forced
    live["report_not_stale"] = freshness != "stale"
    if freshness == "invalid":
        live["report_valid"] = False
    clean = a.strict or a.clean_quit
    if rep or clean:
        allowed = ("tcp_quit",) if clean else (None, "tcp_quit")
        live["clean_quit"] = bool(rep) and rep.get("exit_origin") in allowed
    if clean:
        live["report_fresh"] = freshness == "fresh"

    goal = {}
    if a.until_frame:
        goal[f"reached_frame_{a.until_frame}"] = completion == "until_frame"
    if a.press:
        goal["all_presses_sent"] = not presses
        goal["presses_accepted"] = not rejected
    for label, i in first.items():
        goal[f"{label} x{n}"] = i is not None
    for label, conds in a.expect_final:
        tail = samples[-n:]
        goal[f"final {label}"] = len(tail) == n and all(holds(s, conds) for s in tail)
    log_lines = []
    if a.log_grep:
        log_lines = [ln.strip() for ln in (out / "runtime.log").read_text(errors="replace").splitlines()
                     if any(t in ln for t in a.log_grep)]

    live_ok, goal_ok = all(live.values()), all(goal.values())
    ok = live_ok and goal_ok
    result = {
        "verdict": "PASS" if ok else "FAIL",
        "liveness": {"ok": live_ok, "checks": live},
        "goal": {"ok": goal_ok if goal else None, "checks": goal},
        "completion": completion, "last_frame": last_frame, "returncode": proc.returncode, "forced_stop": forced,
        "rejected_presses": rejected, "unsent_presses": [{"asked": p[0], "press": f"{p[1]:#06x}"} for p in presses],
        "report": freshness, "report_frame": rep.get("frame"), "report_exit_origin": rep.get("exit_origin"),
        "first_met_at_sample": first, "samples": len(samples), "strict": a.strict,
        "last_sample_age_seconds": round(now - last_sample_at, 3) if last_sample_at is not None else None,
        "seen": {k: sorted({s.get(k) for s in samples}, key=str) for k in watch},
        "log": log_lines,
    }
    (out / "result.json").write_text(json.dumps(result, indent=1))
    print(json.dumps(result))
    if not ok:
        failed = [k for k, v in {**live, **goal}.items() if not v]
        print("FAIL", f"(failed: {', '.join(failed)}; completion {completion}, last frame {last_frame}, "
              f"exit code {proc.returncode}; output in {out})")
    elif not goal:
        print("PASS (liveness only: no --until-frame, --press or --expect; this does not prove gameplay was reached)",
              f"({len(samples)} samples, output in {out})")
    else:
        print("PASS", f"({len(samples)} samples, output in {out})")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
