"""The gate's verdicts on made-up runs: what must pass, fail and stay undecided."""
import contextlib
import copy
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import smooth_gate as gate

SCENE = {"scene": {"name": "a", "slot": 1, "route": "up*3"}, "shots": ["p", "q", None], "kinds": "Ri-",
         "inbetweens": 1, "start": 5, "ram": {"2": "r"}, "state": [[f] + [f] * len(gate.COLUMNS) for f in range(1, 10)]}
RUN = {"setup": {"game.toml": "h"}, "env": {"X": "1"}, "start": 5, "scenes": {"a": SCENE}}


class CompareTest(unittest.TestCase):
    def check(self, expected, change=lambda run: None):
        other = copy.deepcopy(RUN)
        change(other)
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()) as out:
            for name, run in (("x", RUN), ("y", other)):
                (Path(tmp) / name).mkdir()
                (Path(tmp) / name / "report.json").write_text(json.dumps(run))
            self.assertEqual(gate.compare(Path(tmp) / "x", Path(tmp) / "y"), expected)
        return out.getvalue()

    def test_same(self):
        self.assertIn("pictures: IDENTICAL   guest state: IDENTICAL", self.check(0))

    def test_picture_differs(self):
        out = self.check(1, lambda r: r["scenes"]["a"]["shots"].__setitem__(1, "other"))
        self.assertIn("pictures: DIFFERENT   guest state: IDENTICAL", out)

    def test_state_differs(self):
        out = self.check(1, lambda r: r["scenes"]["a"]["state"][7].__setitem__(1, 0))
        self.assertIn("pictures: IDENTICAL   guest state: DIFFERENT", out)
        self.assertIn("frame 8 (step 1): RAM writes in order", out)

    def test_ram_image_alone_differs(self):
        self.assertIn("guest state: DIFFERENT", self.check(1, lambda r: r["scenes"]["a"]["ram"].update({"2": "s"})))

    def test_undecided(self):
        self.check(2, lambda r: r["scenes"]["a"].update(error="no in-between was drawn"))
        self.check(2, lambda r: r["setup"].update({"mods/state.toml": "h"}))
        self.check(2, lambda r: r["scenes"].clear())


class RouteTest(unittest.TestCase):
    def test_route(self):
        self.assertEqual(gate.route_steps("none*2 up+cross*3"), [(0xFFFF, 2), (0xBFEF, 3)])
        self.assertEqual(gate.route_steps("2x(cross*1 none*4) start*2"),
                         [(0xBFFF, 1), (0xFFFF, 4)] * 2 + [(0xFFF7, 2)])

    def test_bad_route(self):
        for spec in ("", "up*0"):
            with self.assertRaises(ValueError):
                gate.route_steps(spec)


if __name__ == "__main__":
    unittest.main()
