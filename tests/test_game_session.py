"""The savestate scripts' shared client: refused commands raise, words decode, a savestate waits for its own result."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import game_session as session


class Fake(session.Client):
    def __init__(self, *replies):
        super().__init__(1)
        self.replies = list(replies)

    def call(self, cmd, timeout=15, **args):
        return self.replies.pop(0)


class SessionTest(unittest.TestCase):
    def test_refused_command_raises(self):
        for reply in ({"ok": False}, {"ok": True, "error": "no"}):
            with self.assertRaises(RuntimeError):
                Fake(reply).ok("x")

    def test_word(self):
        self.assertEqual(Fake({"hex": "ff01"}).word(0x80000000, 2), 0x1FF)
        self.assertEqual(Fake({"data": "ff"}).word(0x80000000, 1, signed=True), -1)

    def test_state_request_waits_for_its_own_result(self):
        old = {"generation": 1, "pending": False, "last_ok": True, "last_slot": 3, "last_op": "load"}
        new = {**old, "generation": 2, "last_slot": 4}
        busy = {**new, "pending": True}
        self.assertEqual(session.state_request(Fake(old, {"ok": True}, old, busy, new), "load", 4)["status"], new)
        with self.assertRaises(RuntimeError):
            session.state_request(Fake(old, {"ok": True}, {**new, "last_ok": False}), "load", 4)


if __name__ == "__main__":
    unittest.main()
