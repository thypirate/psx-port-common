"""Exercise the real window search on small synthetic sectors."""
import contextlib
import io
import random
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import audit_exe as audit


class DiscTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.exe = Path(tmp.name) / "sample"
        self.disc = Path(tmp.name) / "disc"
        self.data = random.Random(1).randbytes(512)
        self.exe.write_bytes(self.data)
        self.raw = np.zeros((4, audit.RAW), np.uint8)

    def check(self, expected, *args):
        self.raw.tofile(self.disc)
        output = io.StringIO()
        with patch.object(audit, "BITMAP_BITS", 12), patch.object(audit, "CHUNK", 2048), \
                patch.object(sys, "argv", ["audit_exe", str(self.exe), "--disc", str(self.disc), *args]), \
                contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            self.assertEqual(audit.main(), expected, output.getvalue())
        return output.getvalue()

    def test_no_data_and_form2_only(self):
        self.check(2)
        self.raw[:, 15] = 2
        self.raw[:, 18] = 32
        self.check(2)

    def test_clean_and_short_exe(self):
        self.raw[:, 15] = 2
        self.check(0)
        self.exe.write_bytes(b"tiny")
        self.check(2)

    def test_match_across_batches_skips_form2_and_reports_original_sector(self):
        self.raw[[1, 3], 15] = 2
        self.raw[1, 24 + 2032:24 + 2048] = list(self.data[:16])
        self.raw[3, 24:24 + 496] = list(self.data[16:])
        for width in ("32", "37"):
            self.assertIn("512 bytes = disc LBA 1 +0x7f0", self.check(1, "--min-run", width))

    def test_against_and_public_table(self):
        self.raw[:, 15] = 2
        other = self.exe.with_name("other")
        other.write_bytes(self.data)
        self.assertIn(str(other), self.check(1, "--against", str(other)))
        self.exe.write_bytes(audit.public_tables()[0])
        other.write_bytes(self.exe.read_bytes())
        self.check(0, "--against", str(other))

    def test_scattered_sectors_match_materialized_payload(self):
        rng = random.Random(2)
        self.disc.write_bytes(rng.randbytes(91 * audit.RAW))
        raw = np.fromfile(self.disc, np.uint8).reshape(-1, audit.RAW)
        lbas = np.arange(0, 91, 3)
        original = raw[lbas, audit.USER_OFF:audit.USER_OFF + audit.USER].reshape(-1)
        with self.disc.open("rb") as stream:
            data = audit.Form1Data(stream, lbas)
            for start in [0, 2047, 42000, 300, len(data) - 7, 0]:
                for size in [17, 32, 5000, 34000]:
                    part = slice(start, start + size)
                    np.testing.assert_array_equal(data[part], original[part])
