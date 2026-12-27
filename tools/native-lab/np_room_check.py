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
side = lambda bells=(), **k: json.dumps([dict(bells=list(bells), **k)])
bad = [E.cmd(cmd="roomsweep", db=0), E.cmd(cmd="roomsweep", sec=1), E.cmd(cmd="roomeq", trim=3), E.cmd(cmd="roomeq", sides=side([[5, 3, 1]])), E.cmd(cmd="roomeq", sides=side([[100, 3]])),
       E.cmd(cmd="roomeq", sides=side([[100, 1, 1]] * 25)), E.cmd(cmd="roomeq", sides=side(late=200)), E.cmd(cmd="roomeq", sides=side(gain=3)), E.cmd(cmd="roomeq", guard=5)]
check(all(b.get("ok") is False for b in bad), "settings out of range are refused", bad)
E.cmd(cmd="roomlisten", on=True); time.sleep(.4)
check(any(x.get("ev") == "roomlive" and x.get("step") == "listen" for x in E.events), "it says how loud the microphone is")
E.cmd(cmd="roomeq", sides=side([[1000, -12, 1]]))   # the sweep goes past the correction
E.events = []
a = E.cmd(cmd="roomsweep", db=-20, sec=2, speakers=1); b = E.cmd(cmd="roomsweep"); c = E.cmd(cmd="roundtrip")
check(a.get("ok") and b.get("ok") is False and c.get("ok") is False, "one measurement at a time", [a, b, c])
ev = answer(E, 15); live = [x for x in E.events if x.get("ev") == "roomlive"]; S = ev.get("side", [])
check(ev.get("ok") and len(S) == 1 and all(len(x["db"]) == 241 and len(x["clean"]) == 241 and len(x["low"]) > 7000 for x in S), "it hears the speaker", {k: v for k, v in ev.items() if k not in ("side", "noise")})
mid = [x["db"][8:-12] for x in S]
check(mid and all(max(m) - min(m) < 1 for m in mid), "a cable is a straight line, with a correction on, too", [[min(m), max(m)] for m in mid])
check(abs(ev.get("level", 0) - .1) < .01, "at the level that was asked for", ev.get("level"))
steps = [x["step"] for x in live]; new = [n for x in live for n in x.get("new", [])]
check(len(live) > 40 and [s for i, s in enumerate(steps) if not i or steps[i - 1] != s][-3:] == ["quiet", "sweep", "work"], "it tells how it goes, all the way", len(live))
got = {0: {}}
for n in new:
    for i, v in enumerate(n[2:]): got[n[0]][n[1] + i] = v
check(all(len(got[c]) > 230 for c in got) and any(len(x.get("noise", [])) == 241 for x in live), "the curve grows point by point, and the noise is there", len(got[0]))
off = [abs(got[c][k] - S[c]["db"][k]) for c in got for k in got[c] if 15 < k < 220] if S else [99]
check(max(off) < 4, "and it is much like the one that comes at the end", max(off))
time.sleep(.3); E.cmd(cmd="roomsweep", sec=2, ch=0); ev = answer(E, 15)   # the cable only carries the left channel
check(ev.get("ok") is False and ev.get("fault") == "side" and ev.get("missing") == 1, "a speaker that is not heard is named", {k: ev.get(k) for k in ("fault", "missing")})
time.sleep(.3)
check(E.cmd(cmd="roomsweep", sec=2, through=True, speakers=1).get("ok"), "a check through the correction, one box")
ev = answer(E, 15); S = ev.get("side", [])
check(len(S) == 1 and abs(S[0]["db"][136] - S[0]["db"][60] + 12) < .7, "it hears the 12 dB cut", [S[0]["db"][136] - S[0]["db"][60]] if S else None)
time.sleep(.3); E.events = []; E.cmd(cmd="roomsweep", sec=2, speakers=1, sound="noise"); ev = answer(E, 15); m = [v for x in ev.get("side", []) for v in x["db"][8:-12]]
check(ev.get("ok") and max(m) - min(m) < 1.5 and abs(ev.get("sway", 9)) < .5, "noise in place of the sweep: the cable is a straight line, too", [min(m), max(m), ev.get("sway")] if m else ev)
check(sum(len(n[2:]) > 200 for x in E.events if x.get("ev") == "roomlive" for n in x.get("new", [])) > 2, "and the whole curve is told anew while it plays")
time.sleep(.3); E.cmd(cmd="roomsweep"); time.sleep(1); t = time.time(); E.cmd(cmd="roomstop")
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
for bells, trim in ((None, 0), ([[440, -9, 2]], 0), ([[440, 6, 2]], -6), ([], -12), ([[440, 24, 1]], 0), (None, 0)):
    marks.append(time.time() - T0); ok = E.cmd(cmd="roomeq", sides="[]" if bells is None else side(bells), trim=trim).get("ok"); time.sleep(.5)
    if not ok: check(False, "roomeq", bells)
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
