"""Drive one muted, headless runtime over its debug server: what the ports' savestate-library scripts share.

A port's script adds what depends on its game: memory addresses, the route to a scene and the checks.

  sys.path.insert(0, str(ROOT / "port-common" / "tools"))
  import game_session as session

  class Client(session.Client):
      def sample(self): ...                  # the game's state words

  class Game(session.Game):
      client_class = Client
      env = {"PSX_X_DEBUG_PAUSE": "1"}       # optional

This file contains no game data.
"""

import os
import shutil
import socket
import subprocess
import time
from pathlib import Path

import smoke_boot


class Client(smoke_boot.Client):
    """The smoke test's debug client, without its reachability probe: Game waits for the server itself."""

    def __init__(self, port):
        self.port, self.next_id = port, 1

    def ok(self, cmd, **args):
        reply = self.call(cmd, **args)
        if not reply.get("ok", True) or reply.get("error"):
            raise RuntimeError(f"{cmd}: {reply}")
        return reply

    def word(self, addr, size=4, signed=False):
        r = self.call("read_ram", addr=f"0x{addr:08X}", len=size)
        data = r.get("hex") or r.get("data") or ""
        return int.from_bytes(bytes.fromhex(data[: size * 2]), "little", signed=signed)

    def frame(self):
        return self.call("frame", timeout=5).get("frame", 0)


def wait_for(pred, seconds, interval=0.02):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        v = pred()
        if v:
            return v
        if interval:
            time.sleep(interval)
    raise TimeoutError(f"timed out after {seconds}s")


class Game:
    """One muted, pad-blocked, headless runtime with its own save folder; quits (or kills) only its own PID."""

    client_class = Client
    env = {}

    def __init__(self, exe, out, port, bios, disc, seed_saves=None):
        self.exe, self.out, self.port = Path(exe), Path(out), port
        out.mkdir(parents=True, exist_ok=True)
        self.saves = out / "saves"
        (self.saves / "scph1001").mkdir(parents=True, exist_ok=True)
        for src in seed_saves or ():
            shutil.copyfile(src, self.saves / "scph1001" / Path(src).name)
        env = {**os.environ, "PSX_DEBUG_SERVER": "1", **self.env, **smoke_boot.QUIET}
        with socket.socket() as test:  # fail early if another process owns the port
            if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):  # Windows
                test.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            test.bind(("127.0.0.1", port))
        self.args = [str(self.exe), "--headless", "--no-launcher", "--bios", str(bios), "--disc", str(disc),
                     "--debug-port", str(port), "--memcard-dir", str(self.saves)]
        self.log = (out / "runtime.log").open("w")
        self.proc = subprocess.Popen(self.args, cwd=self.exe.parent, env=env, stdout=self.log,
                                     stderr=subprocess.STDOUT,
                                     creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.client = self.client_class(port)

        def up():
            if self.proc.poll() is not None:
                raise RuntimeError(f"runtime exited {self.proc.returncode}")
            try:
                return self.client.frame() > 0
            except OSError:
                return False
        wait_for(up, 120, 0.25)

    def close(self):
        if self.proc.poll() is None:
            try:
                self.client.call("quit", timeout=8)
            except (OSError, ValueError):
                pass
            try:
                self.proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=20)
        self.log.close()
        return self.proc.returncode


def state_request(c, op, slot):
    """Save or load a savestate and wait until the runtime reports it done."""
    gen = c.ok("savestate_status")["generation"]
    ack = c.ok("savestate", op=op, slot=slot)

    def done():
        s = c.ok("savestate_status")
        return s if s["generation"] != gen and not s["pending"] else None
    status = wait_for(done, 60, 0.002)
    if not status.get("last_ok") or status.get("last_slot") != slot or status.get("last_op") != op:
        raise RuntimeError(f"savestate {op} {slot}: {status}")
    return {"ack": ack, "status": status}


def wait_frames(c, n):
    target = c.frame() + n
    wait_for(lambda: c.frame() >= target, 300, 0.02)


def shot(c, out, stem):
    path = (out / f"{stem}.png").resolve()
    path.unlink(missing_ok=True)
    reply = c.call("screenshot_file", path=path.as_posix(), timeout=30)
    if not reply.get("ok", False):
        raise RuntimeError(f"screenshot_file: {reply}")
    # The file is written after the reply, on the next presented frame.
    wait_for(lambda: path.is_file() and path.stat().st_size > 33, 10, 0.05)
    time.sleep(0.05)
    return path
