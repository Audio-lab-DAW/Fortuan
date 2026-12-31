#!/usr/bin/env python3
"""python3 tools/use-log/test_use.py: made-up logs, and what the watcher finds in them."""
import os, struct, subprocess, sys, tempfile, time, unittest
from pathlib import Path

TMP = Path(tempfile.mkdtemp())
os.environ["FORTUAN_USE_LOG"] = str(TMP)
sys.path.insert(0, str(Path(__file__).parent))
import use

NOW = int(time.time() * 1000) - 600000


def write(name, lines, pid=None, busy=0):
    body = "".join("%d %s\n" % (t, l) for t, l in lines).encode()
    dead = subprocess.Popen(["true"]); dead.wait()
    (TMP / name).write_bytes(struct.pack("<8sQQII32x", b"FNUSE1\n", pid or dead.pid, NOW, busy, 64 + len(body)) + body + b"\0" * 1000)


class Use(unittest.TestCase):
    def setUp(self):
        for p in list(TMP.glob("*.use")) + list(TMP.glob("*.json")) + list(use.OUT.glob("*")):
            p.unlink()

    def seen(self):
        import json
        use.watch()
        try:
            return json.loads((TMP / "watched.json").read_text())["seen"]
        except OSError:
            return {}

    def test_a_good_day_is_silent(self):
        write("20261230-100000-1-001.use", [(0, "start Fortuan 9"), (5, "do command song.play"), (90000, "slow 1 of 60 pictures, worst 40 ms (x)"), (99000, "end closed")])
        self.assertEqual(self.seen(), {})
        self.assertFalse(list(use.OUT.glob("*")))

    def test_a_crash_once_with_what_was_before(self):
        write("20261230-100000-1-001.use", [(0, "start Fortuan 9"), (1, "state 3 tracks, playing"), (60000, "press left 5,5 Mute"), (60001, "do command track.mute")], busy=60001)
        s = self.seen()
        self.assertEqual(list(s), ["crash: it ended without closing, after command track.mute"])
        t = next(use.OUT.glob("*crash.txt")).read_text()
        self.assertIn("3 tracks, playing", t); self.assertIn("press  left 5,5 Mute", t)
        self.assertEqual(self.seen()[list(s)[0]]["n"], 1)

    def test_goes_on_in_the_next_file(self):
        write("20261230-100000-1-001.use", [(0, "start Fortuan 9"), (1, "press left 5,5 Mute")])
        write("20261230-100000-1-002.use", [(2, "start Fortuan 9"), (3, "end closed")])
        self.assertEqual(self.seen(), {})

    def test_hang(self):
        write("20261230-100000-1-001.use", [(0, "start Fortuan 9"), (590000, "do command file.open")], pid=os.getpid(), busy=590000)
        s = self.seen()
        self.assertEqual(list(s), ["hang: it hangs, after command file.open"])
        self.assertEqual(list(self.seen().values())[0]["n"], 1, "said once")

    def test_the_rules(self):
        L = [(0, "start Fortuan 9"), (5000, "stall 900 ms in drawing")]
        L += [(20000 + i * 1000, "gap 2 in the sound") for i in range(4)]
        L += [(30000 + i * 1000, "slow 9 of 60 pictures, worst 80 ms (x)") for i in range(5)]
        L += [(40000, "edit Volume | tracks.1.vol=0.5"), (40500, "stall 700 ms in a press")]
        L += [(50000 + i * 500, "do command edit.undo") for i in range(5)]
        L += [(60000 + i * 500, "press left 100,%d Freeze < track header" % (200 + i)) for i in range(4)]
        L += [(70000 + i * 500, "press left %d,200 arrangement" % (100 + i * 50)) for i in range(6)]
        L += [(80000, "says 3 Could not save, 12 left"), (80001, "says 0 Saved")]
        write("20261230-100000-1-001.use", L + [(99000, "end closed")])
        self.assertEqual(sorted(k.split(":")[0] for k in self.seen()), ["error", "gaps", "nothing", "slow", "stall", "undo"])
        self.assertIn("stall: it stood still in a press, after Volume", self.seen())
        self.assertIn("error: Could not save, # left", (use.OUT / "List.txt").read_text())

    def test_what_grows_is_read_once(self):
        L = [(0, "start Fortuan 9"), (20000, "stall 900 ms in drawing")]
        write("20261230-100000-1-001.use", L, pid=os.getpid())
        self.assertEqual(list(self.seen().values())[0]["n"], 1)
        write("20261230-100000-1-001.use", L + [(30000, "key A"), (31000, "stall 900 ms in drawing")], pid=os.getpid())
        self.assertEqual(list(self.seen().values())[0]["n"], 2)
        self.assertEqual(list(self.seen().values())[0]["n"], 2)


if __name__ == "__main__":
    unittest.main()
