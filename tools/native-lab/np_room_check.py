"""Room correction in 421Thalamus (np_room.h): the sweep, what it says, and the bells that put a room right.
Any machine; the engine on its null device, whose input is a cable from its output.

    python3 tools/native-lab/np_room_check.py build/alengine build/albus [outdir]
"""
import json, math, os, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
base = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
SR, results = 48000, []

def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:300]), flush=True)

def engine(name):
    out = os.path.join(base, name); os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.startswith("rec.wav"): os.remove(os.path.join(out, f))
    sys.argv = [sys.argv[0], exe, albus, out]
    src = open(os.path.join(HERE, "engine_project_test.py")).read().replace('if "ev" in m: continue', 'if "ev" in m: self.events = getattr(self, "events", []) + [m]; continue')
    g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
    E = g["Engine"](); time.sleep(.2)
    check(E.cmd(cmd="open", rate=SR, buffer=256).get("ok"), name + ": the device opens")
    return E, lambda: g["wav_floats"](os.path.join(out, "rec.wav"))

def bye(E):
    E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(5)

rms = lambda v: math.sqrt(sum(x * x for x in v) / max(1, len(v)))
def answer(E, wait):
    t = time.time()
    while time.time() - t < wait:
        for x in getattr(E, "events", []):
            if x.get("ev") == "roomsweep": E.events.remove(x); return x
        time.sleep(.05)
    return {}

# ---- the sweep over the cable: a straight line
E, rec = engine("sweep")
check(E.cmd(cmd="caps").get("room"), "the engine says that it can")
bad = [E.cmd(cmd="roomsweep", db=0), E.cmd(cmd="roomeq", trim=3), E.cmd(cmd="roomeq", bells="[[5,3,1]]"), E.cmd(cmd="roomeq", bells="[[100,3]]"), E.cmd(cmd="roomeq", bells=json.dumps([[100, 1, 1]] * 17))]
check(all(b.get("ok") is False for b in bad), "settings out of range are refused", bad)
E.cmd(cmd="roomeq", bells="[[1000,-12,1]]")   # the sweep goes past the correction
a = E.cmd(cmd="roomsweep", db=-20); b = E.cmd(cmd="roomsweep"); c = E.cmd(cmd="roundtrip")
check(a.get("ok") and b.get("ok") is False and c.get("ok") is False, "one measurement at a time", [a, b, c])
ev = answer(E, 40)
db = ev.get("db", [])
check(ev.get("ok") and len(db) == 241 and len(ev["clean"]) == 241, "it hears the sweep", {k: v for k, v in ev.items() if k not in ("db", "clean")})
mid = db[8:-12]
check(mid and max(mid) - min(mid) < 1, "a cable is a straight line, with a correction on, too", [min(mid or [0]), max(mid or [0])])
check(abs(ev.get("level", 0) - .1) < .01, "at the level that was asked for", ev.get("level"))
time.sleep(.3)
check(E.cmd(cmd="roomsweep").get("ok"), "it can measure again")
time.sleep(1); t = time.time(); E.cmd(cmd="roomstop")
got = E.cmd(cmd="roomsweep")
while not got.get("ok") and time.time() - t < 3: time.sleep(.05); got = E.cmd(cmd="roomsweep")
check(got.get("ok") and not answer(E, .2), "stopped: no answer, and free again at once", got)
bye(E)   # and quit while it measures
check(E.p.returncode == 0, "quits while measuring")
r = rec()
check(all(math.isfinite(v) for v in r) and max(map(abs, r)) < .11, "never louder than asked", max(map(abs, r)))

# ---- the bells, on the engine's own tone (440 Hz)
E, rec = engine("bells")
E.cmd(cmd="source", type="tone"); time.sleep(.4)
marks, T0 = [], time.time()
for bells, trim in (("[]", 0), ("[[440,-9,2]]", 0), ("[[440,6,2]]", -6), ("[]", -12), ("[[440,24,1]]", 0), ("[]", 0)):
    marks.append(time.time() - T0); ok = E.cmd(cmd="roomeq", bells=bells, trim=trim).get("ok"); time.sleep(.5)
    if not ok: check(False, "roomeq " + bells)
end = time.time(); bye(E); L = rec()[0::2]; start = len(L) / SR - (end - T0)
part = lambda k: L[int((marks[k] + start + .2) * SR):int((marks[k] + start + .4) * SR)]
base0 = rms(part(0)); g = [20 * math.log10(max(1e-9, rms(part(k)) / base0)) for k in range(6)]
check(base0 > .01, "the tone sounds", base0)
check(abs(g[1] + 9) < .3 and abs(g[2]) < .3 and abs(g[3] + 12) < .1 and abs(g[5]) < .01, "cut, lift with trim, trim alone, none", g)
check(max(map(abs, L)) <= 1, "24 dB up stays under full scale", max(map(abs, L)))
step = max(abs(b - a) for a, b in zip(part(0), part(0)[1:]))
i, j = int((marks[1] + start - .1) * SR), int((marks[1] + start + .2) * SR)
check(max(abs(b - a) for a, b in zip(L[i:j], L[i + 1:j])) < step * 1.1, "no click when it changes")

print("%d checks, %d failed" % (len(results), results.count(False)))
sys.exit(1 if False in results else 0)
