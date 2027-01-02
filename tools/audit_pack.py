"""Check that a translation pack (or any release file) holds no game data, no game code and no private path.

Usage: python -I port-common/tools/audit_pack.py <pack.zip | folder> --disc <track1.bin> --toml game.toml
                    [--known FILE|FOLDER|ZIP ...] [--against FILE ...] [--private TEXT ...] [--min-run 32] [--no-control]

Three checks over every file, archives inside it unpacked:
1. disc bytes: no run of --min-run bytes that is also on the disc, or in an --against file (a retail BIOS). The search is
   audit_exe.py's. It finds copied data. It cannot find translated code: compiled from C, that shares no bytes with the disc.
2. game code: no object, bitcode, cache entry or program names a translated function of this game. The translator calls
   them func_<address>; game.toml gives the address range. C files with such a name are refused too. A name can be
   stripped, so this check alone is no proof: the pack is also built where the game never existed (build_translate_pack.py).
3. private paths: no file names a Windows user folder or a --private text.

Check 1 leaves out files that are byte for byte the same as a --known one: the official compiler, the official Python,
OpenBIOS (MIT licence; its functions end like every MIPS function, which makes 32-byte runs that games have too). Checks 2
and 3 still read them. It also sets one text aside that the console's tools and many games hold (PUBLIC_TEXT).

Each run also checks a planted file that holds a piece of the disc, and plants a function name and a user folder, and
requires that every check finds its own (--no-control skips that). Exit status 0: clean, 1: something found, 2: bad input or a check
that did not find its control. Needs numpy 2. The disc and the pack are untrusted data: run with -I.

Shared by the ports (psx-port-common, MIT). It holds no game data.
"""
import argparse
import contextlib
import hashlib
import io
import re
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_exe  # noqa: E402
from pack_scan import game_names, members, pack_files, private_names, text_range  # noqa: E402

np = audit_exe.np
BATCH = 160 << 20  # bytes compared with the disc at a time: bounds the memory
CONTROL = "(control)"
PUBLIC_TEXT = (b"Sony Computer Entertainment Inc.",)  # from the licence line in every boot file's header


def disc_runs(blob, a):
    """audit_exe's comparison of one blob; its report when it finds something, else ''."""
    with tempfile.TemporaryDirectory() as folder:
        f = Path(folder) / "blob"
        f.write_bytes(blob)
        out, err = io.StringIO(), io.StringIO()
        old = sys.argv
        sys.argv = ["audit_exe.py", str(f), "--disc", str(a.disc), "--min-run", str(a.min_run), "--show", "1000",
                    *[x for p in a.against for x in ("--against", str(p))]]
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = audit_exe.main()
        finally:
            sys.argv = old
    if code not in (0, 1):
        raise SystemExit(f"the disc comparison failed: {err.getvalue()}")
    return err.getvalue() if code else ""


def known_digests(paths):
    out = set()
    for path in paths:
        for f in (path.rglob("*") if path.is_dir() else [path]):
            if f.is_file():
                out |= {hashlib.sha256(data).digest() for _, data in members(f.read_bytes(), f.name)}
    return out


def disc_piece(a):
    """64 bytes of the disc that no rule sets aside: the control of check 1."""
    with a.disc.open("rb") as stream:
        data = audit_exe.Form1Data(stream, audit_exe.form1_sectors(stream, a.disc.stat().st_size // audit_exe.RAW))
        for at in range(len(data) // 3, len(data) - 64, 2048):
            block = np.array(data[at:at + 64])
            if not audit_exe.trivial(block, 33, 32).any():
                return block.tobytes()
    raise SystemExit("no piece of the disc fits as a control")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("pack", type=Path)
    ap.add_argument("--disc", type=Path, required=True)
    ap.add_argument("--toml", type=Path, required=True)
    ap.add_argument("--against", type=Path, action="append", default=[])
    ap.add_argument("--known", type=Path, action="append", default=[], help="official file, folder or zip: no disc comparison")
    ap.add_argument("--private", action="append", default=[], help="a text that no file may hold")
    ap.add_argument("--min-run", type=int, default=32)
    ap.add_argument("--no-control", action="store_true")
    a = ap.parse_args()
    for f in (a.pack, a.disc, a.toml, *a.against, *a.known):
        if not f.exists():
            print(f"no such file: {f}", file=sys.stderr)
            return 2
    low, high = text_range(a.toml.read_text(encoding="utf-8"), a.toml)
    extra = [t.encode() for t in a.private if t]
    known = known_digests(a.known)
    bad, blob, names, size, total, count, skipped, seen, control = [], [], [], 0, 0, 0, 0, set(), False

    def add(name, data):
        nonlocal size
        names.append((size, name))
        blob.extend([data, bytes(64)])  # the gap keeps runs inside one file
        size += len(data) + 64

    def flush():
        nonlocal blob, names, size, control
        for line in disc_runs(b"".join(blob), a).splitlines()[1:] if blob else []:
            m = re.search(r"exe \+0x([0-9a-f]+), (\d+) bytes = (.*?): ", line)
            owner = next(n for start, n in reversed(names) if start <= int(m[1], 16)) if m else ""
            if owner == CONTROL:
                control = True
            else:
                bad.append(f"disc bytes: {owner}: {m[2]} bytes = {m[3]}" if m else "disc bytes: " + line.strip())
        blob, names, size = [], [], 0

    if not a.no_control:
        add(CONTROL, bytes(range(200)) + disc_piece(a) + bytes(range(200)))
    for name, data in pack_files(a.pack):
        count += 1
        total += len(data)
        if private_names(data, extra):
            bad.append(f"private path: {name}: a user folder or a private text")
        code = game_names(name, data, low, high)
        if code:
            bad.append(f"game code: {name}: {len(code)} translated function(s), {code[0]} first")
        digest = hashlib.sha256(data).digest()
        if digest in known:
            skipped += 1
        elif digest not in seen:
            seen.add(digest)
            for text in PUBLIC_TEXT:
                data = data.replace(text, bytes(len(text)))
            add(name, data)
            if size >= BATCH:
                flush()
    flush()
    if not count:
        print("the pack is empty", file=sys.stderr)
        return 2
    print(f"{a.pack}: {count} files, {total / 1e6:.0f} MB checked; {skipped} official files not compared with the disc")
    if a.pack.is_file():  # ties this output to one file: kit/attach_translate_pack.py asks for it
        print(f"sha256 {hashlib.sha256(a.pack.read_bytes()).hexdigest()}")
    if not a.no_control:
        found = {"disc bytes": control,
                 "game code": game_names("x.obj", b"\0\0func_%08X\0" % (low + 0x1234), low, low + 0x10000) != [],
                 "private paths": private_names(b"\0C:\\Users\\" + b"somebody\\x\0", []) != []}
        for name, ok in found.items():
            print(f"control, {name}: {'found' if ok else 'NOT FOUND'}")
        if not all(found.values()):
            return 2
    for line in bad[:40]:
        print("  " + line, file=sys.stderr)
    print(f"NOT CLEAN: {len(bad)} finding(s)" if bad else "clean")
    return 1 if bad else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ValueError as exc:  # a damaged archive, a link, a game.toml without the address range
        print(f"error: {exc}", file=sys.stderr)
        sys.exit(2)
