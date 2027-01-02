"""Check that a build holds no bytes copied from the game disc or a retail BIOS.

Usage: python -I port-common/tools/audit_exe.py <exe> --disc <image.bin> [--aot aot/overlays.json [--psxrecomp DIR]]
                                                [--against FILE ...] [--min-run 32] [--show 20]

Every run of --min-run (default 32) bytes of the exe is compared with every run of the same length on the disc
(the 2048-byte user data of its Mode 2 Form 1 sectors: the boot EXE, overlays, archives; Form 2 sectors are XA
audio and movies) and in each --against file (a retail BIOS, say). --disc is the raw image of the data track (track 1
of a multi-track image). When the game's code is packed on the disc, --aot names the PSXRecomp recipe that unpacks it
(aot/overlays.json, sector_lz_files images): the files are unpacked in memory with the framework's own decoder
(--psxrecomp, default: the psxrecomp/ folder beside the recipe's folder), checked against the recipe's hashes and
compared too. The release exe is compiled from C translated from the game's code, so it should hold machine code of
its own and none of the disc's bytes. A shared run means game code or data was embedded in it (a raw image, a table
copied verbatim).

Runs any binary may share by chance are ignored: those with fewer than 12 distinct byte values (zero fill,
sparse tables) and those whose bytes follow a repeating step with a period of 8 or less, give or take 6 breaks
(padding, counting tables like 00 01 00 02 00 03, digit strings). Together they set aside about 7% of the boot
EXE's 32-byte code runs, so any copied block of code longer than a few dozen bytes is still caught. Exe runs that lie
at least half inside a standard public table are ignored too: the CRC-32 table (polynomial 0xEDB88320, 256 32-bit
entries) is in zlib and the other libraries a build links, and a game that checks its data with CRC-32 holds the same
1 KiB. The tool computes the table itself; it is a property of the polynomial, not data from any game. Exit status 0: clean; 1: shared
runs found, listed with exe offsets and disc files; 2: bad input. Needs numpy 2 (a port's build-win-tools/venv
has it). The disc is untrusted data: run with -I.

Shared by the ports (psx-port-common, MIT). It holds no game data: every game-specific input is an argument.
"""

import argparse
import hashlib
import json
import os
import struct
import sys
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

try:
    import numpy as np
except ImportError:
    sys.exit("audit_exe.py needs numpy 2 (pip install numpy, or use the port's build-win-tools/venv python)")

RAW, USER_OFF, USER = 2352, 24, 2048
CHUNK = 1 << 20  # Windows per batch. Several 64-bit temporary arrays coexist during the search.
MIN_DISTINCT = 12
MAX_PERIOD = 8
MAX_BREAKS = 6  # a step pattern may break this often in a window (00 00 30 31 .. 39 61 62: digit tables)
BITMAP_BITS = 30  # prefilter: 2^30 bits (128 MiB) set from the exe's hashes
U = np.uint64
K = [U(c) for c in (0x9E3779B97F4A7C15, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9, 0x27D4EB2F165667C5,
                    0xFF51AFD7ED558CCD)]


def window_hashes(b, n, w):
    """64-bit hash (never 0) of b[i:i+w] for i in range(n). len(b) >= n + w - 1."""
    # Every unaligned little-endian 64-bit word of b, as a strided view (no copy).
    words = np.ndarray((n + w - 8,), "<u8", buffer=np.ascontiguousarray(b), strides=(1,))
    h = np.zeros(n, U)
    with np.errstate(over="ignore"):
        offs = list(range(0, w - 7, 8)) + ([w - 8] if (w - 8) % 8 else [])
        for j, off in enumerate(offs):
            h ^= words[off:off + n] * K[j % 4]
            h = (h << U(13)) | (h >> U(51))
        h ^= h >> U(31)
        h *= K[4]
        h ^= h >> U(29)
    h[h == 0] = 1
    return h


def trivial(b, n, w):
    """True for windows any binary may hold: few distinct bytes, or a step pattern of period <= MAX_PERIOD."""
    out = np.zeros(n, bool)
    s = b[:n + w - 1].astype(np.int16)
    for p in range(1, MAX_PERIOD + 1):
        # Second difference over lag p is 0 mod 256 for every lane of a counter or a repeat; allow a few breaks.
        bent = ((s[2 * p:] - 2 * s[p:-p] + s[:-2 * p]) & 0xFF) != 0
        cs = np.concatenate(([0], np.cumsum(bent, dtype=np.int32)))
        span = w - 2 * p
        out |= (cs[span:span + n] - cs[:n]) <= MAX_BREAKS
    # Distinct byte values: OR one-hot 256-bit sets over the window by doubling, then count bits.
    lanes = []
    for q in range(4):
        v = np.where((b[:n + w - 1] >> 6) == q, U(1) << (b[:n + w - 1] & 63).astype(U), U(0))
        span = 1
        while span < w:
            step = min(span, w - span)
            v = v[:len(v) - step] | v[step:]
            span += step
        lanes.append(np.bitwise_count(v[:n]).astype(np.int16))
    out |= sum(lanes) < MIN_DISTINCT
    return out


def form1_sectors(stream, count):
    """Scan sector headers in separate mappings so old pages can leave the working set."""
    blocks = []
    batch = max(1, CHUNK // RAW)
    for base in range(0, count, batch):
        length = min(batch, count - base)
        rows = np.memmap(stream, mode="r", dtype=np.uint8, offset=base * RAW, shape=(length, RAW))
        blocks.append(base + np.flatnonzero((rows[:, 15] == 2) & ((rows[:, 18] & 0x20) == 0)))
    return np.concatenate(blocks)


class Form1Data:
    """Logical disc payload with byte offsets in the concatenated Form 1 sectors.

    Gather a batch on demand. chunks() already includes the w-1 trailing
    bytes needed for matches crossing a chunk boundary. Match confirmation uses the same offset mapping.
    """
    def __init__(self, stream, lbas):
        self.stream = stream
        self.lbas = lbas
        self.base = 0
        self.cache = np.empty(0, np.uint8)

    def __len__(self):
        return len(self.lbas) * USER

    def __getitem__(self, key):
        start, stop, step = key.indices(len(self))
        if step != 1:
            raise ValueError("only contiguous disc slices are supported")
        if stop <= start:
            return self.cache[:0]
        if start < self.base or stop > self.base + len(self.cache):
            first = start // USER
            last = (stop + USER - 1) // USER
            # Keep one batch for adjacent slices when confirming a run byte for byte.
            lbas = self.lbas[first:max(last, first + 16)]
            base = int(lbas[0])
            count = int(lbas[-1]) + 1 - base
            rows = np.memmap(self.stream, mode="r", dtype=np.uint8, offset=base * RAW, shape=(count, RAW))
            self.cache = rows[lbas - base, USER_OFF:USER_OFF + USER].reshape(-1)
            self.base = first * USER
        return self.cache[start - self.base:stop - self.base]


def chunks(data, w, filtered, skip=None):
    for start in range(0, max(len(data) - w + 1, 0), CHUNK):
        n = min(CHUNK, len(data) - w + 1 - start)
        b = data[start:start + n + w - 1]
        h = window_hashes(b, n, w)
        if filtered:
            h[trivial(b, n, w)] = 0
        if skip is not None:
            h[skip[start:start + n]] = 0
        yield start, h


def public_tables():
    """Standard tables that libraries hold, computed here: the CRC-32 table (reflected polynomial 0xEDB88320), in both
    byte orders."""
    t = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0xEDB88320 if c & 1 else c >> 1
        t.append(c)
    return [struct.pack("<256I", *t), struct.pack(">256I", *t)]


def public_table_windows(exe, w):
    """True for the exe's windows that lie at least half inside a public table (public_tables())."""
    skip = np.zeros(max(len(exe) - w + 1, 0), bool)
    data = exe.tobytes()
    for table in public_tables():
        at = data.find(table)
        while at >= 0:
            # Window starts whose first w/2 bytes, or last w/2 bytes, are table bytes.
            lo, hi = max(at - w // 2, 0), min(at + len(table) - w // 2 + 1, len(skip))
            skip[lo:hi] = True
            at = data.find(table, at + 1)
    return skip


def iso_files(sectors):
    """(lba, size, path) of every file in the ISO9660 tree, read from the raw sectors."""
    def user(lba, count):
        return b"".join(sectors[i, USER_OFF:USER_OFF + USER].tobytes() for i in range(lba, lba + count))

    def walk(lba, size, prefix):
        data = user(lba, (size + USER - 1) // USER)
        pos = 0
        while pos < size:
            rec_len = data[pos]
            if rec_len == 0:
                pos = (pos // USER + 1) * USER
                continue
            rec = data[pos:pos + rec_len]
            ext_lba, ext_size = struct.unpack_from("<I", rec, 2)[0], struct.unpack_from("<I", rec, 10)[0]
            name = rec[33:33 + rec[32]]
            pos += rec_len
            if name in (b"\x00", b"\x01"):
                continue
            path = prefix + name.decode("ascii", "replace").split(";")[0]
            if rec[25] & 0x02:
                yield from walk(ext_lba, ext_size, path + "/")
            else:
                yield ext_lba, ext_size, path

    try:
        pvd = user(16, 1)
        if pvd[1:6] != b"CD001":
            return []
        root = pvd[156:190]
        return sorted(walk(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0], ""))
    except (IndexError, UnicodeError, struct.error):
        return []
    finally:
        # The recursive generator otherwise retains its closure (including the disc mapping) until GC.
        del walk


def unpacked_files(recipe, sectors, files, psxrecomp):
    """(name, bytes) of every file the recipe's sector_lz_files images unpack, each checked against its hash.

    The decoder is the framework's (psxrecomp/tools/sector_lz_files.py), loaded from the user's checkout at run time,
    not copied here."""
    sys.path.insert(0, str(psxrecomp.resolve() / "tools"))
    try:
        from sector_lz_files import unpack
    except ImportError:
        sys.exit(f"--aot needs the framework's tools/sector_lz_files.py; not found under {psxrecomp} (--psxrecomp)")

    def num(v):
        return int(v, 0) if isinstance(v, str) else v

    by_path = {path.upper(): (lba, size) for lba, size, path in files}
    out = []
    for image in json.loads(recipe.read_text(encoding="utf-8"))["images"]:
        if image["method"] != "sector_lz_files":
            continue
        for item in image["files"]:
            lba, size = by_path[item["file"].upper()]
            count = (size + USER - 1) // USER
            data = sectors[lba:lba + count, USER_OFF:USER_OFF + USER].tobytes()[:size]
            body = unpack(data, header_offset=num(item["header_offset"]), **{
                k: num(image[k]) for k in ("sector_size", "distance_bits", "min_match", "end_word")})
            if hashlib.sha256(body).hexdigest() != item["decoded_sha256"]:
                sys.exit(f"{item['file']}: the unpacked bytes do not match {recipe}")
            out.append((f"{item['file']} unpacked", np.frombuffer(body, np.uint8)))
    if not out:
        sys.exit(f"{recipe} unpacks no files")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("exe", type=Path)
    ap.add_argument("--disc", type=Path, required=True, help="raw MODE2/2352 image (.bin)")
    ap.add_argument("--aot", type=Path, help="recipe of the packed game code (aot/overlays.json): compare with it too")
    ap.add_argument("--psxrecomp", type=Path,
                    help="PSXRecomp checkout whose decoder --aot uses (default: psxrecomp/ beside the recipe's folder)")
    ap.add_argument("--against", type=Path, action="append", default=[], help="another file to compare (raw bytes)")
    ap.add_argument("--min-run", type=int, default=32)
    ap.add_argument("--show", type=int, default=20, help="shared runs to list")
    a = ap.parse_args()
    w = a.min_run
    if w < 2 * MAX_PERIOD + 8:
        sys.exit(f"--min-run must be at least {2 * MAX_PERIOD + 8}")
    for f in [a.exe, a.disc, *([a.aot] if a.aot else []), *a.against]:
        if not f.is_file():
            print(f"no such file: {f}", file=sys.stderr)
            return 2

    size = a.disc.stat().st_size
    if size % RAW or size == 0:
        print(f"{a.disc} is not a raw 2352-byte-sector image", file=sys.stderr)
        return 2
    if a.exe.stat().st_size < w:
        print(f"{a.exe}: shorter than --min-run ({w} bytes)", file=sys.stderr)
        return 2
    with a.disc.open("rb") as stream:
        form1 = form1_sectors(stream, size // RAW)
        if len(form1) * USER < w:
            print(f"{a.disc}: insufficient Mode 2 Form 1 data ({len(form1)} sectors), check the data track",
                  file=sys.stderr)
            return 2
        sources = [(f"disc ({len(form1)} Form 1 sectors)", Form1Data(stream, form1))]
        # Map the whole image only for random access to ISO metadata and optional packed files.
        sectors = np.memmap(stream, mode="r", dtype=np.uint8, shape=(size // RAW, RAW))
        files = iso_files(sectors)
        if a.aot:
            root = a.psxrecomp or a.aot.resolve().parent.parent / "psxrecomp"
            sources += unpacked_files(a.aot, sectors, files, root)
        del sectors
        return compare(a, sources, files, form1)


def compare(a, sources, files, form1):
    w = a.min_run
    sources += [(str(f), np.fromfile(f, np.uint8)) for f in a.against]

    def where(src, off):
        if src != 0:
            return f"{sources[src][0]} +0x{off:x}"
        lba = int(form1[off // USER])
        for flba, size, path in files:
            if flba <= lba < flba + max(1, (size + USER - 1) // USER):
                return f"disc {path} +0x{(lba - flba) * USER + off % USER:x}"
        return f"disc LBA {lba} +0x{off % USER:x}"

    exe = np.fromfile(a.exe, np.uint8)
    skip = public_table_windows(exe, w)
    index = np.concatenate([h[h != 0] for _, h in chunks(exe, w, True, skip)])
    index.sort()
    if not len(index):
        index = np.array([0], U)  # nothing to look for; hash 0 never occurs
    # Bitmap of the hashes' top bits: most disc windows are rejected by one lookup before the binary search.
    bitmap = np.zeros(1 << (BITMAP_BITS - 3), np.uint8)
    top = index >> U(64 - BITMAP_BITS)
    byte = (top >> U(3)).astype(np.int64)
    starts = np.flatnonzero(np.concatenate(([True], byte[1:] != byte[:-1])))
    bitmap[byte[starts]] = np.bitwise_or.reduceat((U(1) << (top & U(7))).astype(np.uint8), starts)
    del top, byte, starts
    first = {}  # hash -> (source, offset) of its first sighting

    def look_up(b, n):
        """(offset in b, hash) of the windows of b that the exe may hold."""
        h = window_hashes(b, n, w)
        top = h >> U(64 - BITMAP_BITS)
        cand = np.flatnonzero((bitmap[(top >> U(3)).astype(np.int64)] >> (top & U(7)).astype(np.uint8)) & 1)
        hc = h[cand]
        pos = np.minimum(np.searchsorted(index, hc), len(index) - 1)
        hit = index[pos] == hc
        return cand[hit], hc[hit]

    # numpy works outside Python's lock, so threads share the search. Only this thread reads the sources, and it takes
    # the results in order: the first sighting stays the first. A few chunks at a time bound the memory.
    threads = min(os.cpu_count() or 1, 12)
    with ThreadPoolExecutor(threads) as pool:
        waiting = deque()

        def take():
            si, start, job = waiting.popleft()
            for i, value in zip(*job.result()):
                first.setdefault(int(value), (si, start + int(i)))

        for si, (_, data) in enumerate(sources):
            for start in range(0, max(len(data) - w + 1, 0), CHUNK):
                n = min(CHUNK, len(data) - w + 1 - start)
                waiting.append((si, start, pool.submit(look_up, data[start:start + n + w - 1], n)))
                if len(waiting) > 2 * threads:
                    take()
        while waiting:
            take()
    print(f"{a.exe}: {len(exe)} bytes, {len(index)} non-trivial {w}-byte runs ({int(skip.sum())} in public tables set"
          " aside); compared with "
          + ", ".join(f"{name} ({len(d)} bytes)" for name, d in sources))

    # Hash matches are candidates; confirm byte for byte and merge overlapping exe windows into runs.
    shared = []
    if first:
        wanted = np.array(sorted(first), U)
        for start, h in chunks(exe, w, True, skip):
            for i in np.flatnonzero(np.isin(h, wanted)):
                e = start + int(i)
                si, off = first[int(h[i])]
                if np.array_equal(exe[e:e + w], sources[si][1][off:off + w]):
                    shared.append((e, si, off))
    if not shared:
        print("clean: no shared runs")
        return 0
    runs = []
    for e, si, off in shared:
        if runs and e <= runs[-1][0] + runs[-1][1]:
            runs[-1][1] = e + w - runs[-1][0]
        else:
            runs.append([e, w, si, off])
    total = sum(r[1] for r in runs)
    print(f"NOT CLEAN: {len(runs)} run(s), {total} bytes of the exe also appear in the sources", file=sys.stderr)
    for e, length, si, off in sorted(runs, key=lambda r: -r[1])[:a.show]:
        print(f"  exe +0x{e:x}, {length} bytes = {where(si, off)}: {exe[e:e + 16].tobytes().hex(' ')} ...",
              file=sys.stderr)
    if len(runs) > a.show:
        print(f"  ... and {len(runs) - a.show} more", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
