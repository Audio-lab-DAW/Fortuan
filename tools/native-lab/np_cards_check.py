"""Several sound cards in 421Thalamus (np_cards.h): a second card with a crystal of its own plays along, stays in step, comes and goes.
Any machine; the engine on its two null devices. How exactly they stay together: native/tests/follow_check.cpp.

    python3 tools/native-lab/np_cards_check.py build/alengine build/albus [outdir]
"""
import json, math, os, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
base = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
SR, results = 48000, []

def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:300]), flush=True)

def engine(name, **env):
    out = os.path.join(base, name); os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.startswith("rec.wav"): os.remove(os.path.join(out, f))
    os.environ.update(env); sys.argv = [sys.argv[0], exe, albus, out]
    src = open(os.path.join(HERE, "engine_project_test.py")).read().replace('if "ev" in m: continue', 'if "ev" in m: self.events = getattr(self, "events", []) + [m]; continue')
    g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
    E = g["Engine"](); time.sleep(.2)
    check(E.cmd(cmd="open", rate=SR, buffer=256).get("ok"), name + ": the device opens")
    return E, lambda name: g["wav_floats"](os.path.join(out, name))

def bye(E):
    E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(5)

rms = lambda v: math.sqrt(sum(x * x for x in v) / max(1, len(v)))
def beside(v, hz, sr):   # what is left when the best sine of about this pitch is taken away, against the sine
    best = 1e9
    for f in [hz * (1 + k * 2e-5) for k in range(-15, 16)]:
        w = 2 * math.pi * f / sr; c = [math.cos(w * i) for i in range(len(v))]; s = [math.sin(w * i) for i in range(len(v))]
        a = 2 * sum(x * y for x, y in zip(v, c)) / len(v); b = 2 * sum(x * y for x, y in zip(v, s)) / len(v)
        best = min(best, rms([x - a * y - b * z for x, y, z in zip(v, c, s)]))
    return best / max(1e-9, rms(v))
def until(E, ok, wait):
    t = time.time()
    while time.time() - t < wait:
        r = E.cmd(cmd="cardstat")
        if ok(r): return r
        time.sleep(.1)
    return r
CARD = json.dumps([{"uid": "al-null-2", "ms": 0, "db": 0}])

E, rec = engine("cards", AL_NULL_PPM2="200")
bad = [E.cmd(cmd="cards", list="[{}]"), E.cmd(cmd="cards", list=json.dumps([{"uid": "al-null-2", "ms": 900}])), E.cmd(cmd="cards", list=json.dumps([{"uid": "a"}, {"uid": "a"}])), E.cmd(cmd="cardline")]
check(all(b.get("ok") is False for b in bad), "what makes no sense is refused", [b.get("error") for b in bad])
E.cmd(cmd="source", type="tone"); time.sleep(.3)
a = E.cmd(cmd="cards", list=CARD)
check(a.get("ok") and len(a["cards"]) == 1 and a["later"] > 0, "a second card; the first one waits for it", a)
s = until(E, lambda r: r["cards"][0]["state"] == "in step", 4)
check(s["cards"][0]["state"] == "in step", "in step within a few seconds", s)
s = E.cmd(cmd="cards", list=json.dumps([{"uid": "al-null-1"}, {"uid": "nobody"}, {"uid": "al-null-2"}]))
check([c["state"] == "off" for c in s["cards"]] == [True, True, False], "the leader itself and a card that is not there stay out, the other goes on", s)
E.cmd(cmd="cards", list=CARD); s = until(E, lambda r: r["cards"][0]["state"] == "in step", 4)
E.cmd(cmd="null", change="rate", value=44100, id=2); E.cmd(cmd="cards", list=CARD)
s = until(E, lambda r: r["cards"][0]["state"] == "in step", 4)
check(s["cards"][0]["state"] == "in step" and s["cards"][0]["rate"] == 44100, "the same at another rate", s)
time.sleep(14); s = E.cmd(cmd="cardstat"); c = s["cards"][0]
check(abs(c["ppm"] + 200) < 80 and abs(c["offMs"]) < 1 and c["gaps"] <= 1, "it found out how far the crystals are apart", c)
r = E.cmd(cmd="cardline"); check(r.get("ok"), "lining up begins", r)
time.sleep(.2); check(E.cmd(cmd="cards", list="[]").get("ok") is False and E.cmd(cmd="roomsweep").get("ok") is False, "one measurement at a time")
ev, t = {}, time.time()
while not ev and time.time() - t < 14: time.sleep(.05); ev = next((x for x in getattr(E, "events", []) if x.get("ev") == "cardline"), {})
check(ev.get("ok") is False and ev.get("silent") == 1, "the microphone hears only the first card: the second is named", ev)
time.sleep(1.5); s = E.cmd(cmd="cards", list="[]")
check(s.get("ok") and s["cards"] == [] and s["later"] == 0, "back to one card", s)
time.sleep(.5); bye(E); check(E.p.returncode == 0, "and it quits")
def rate(name): return int.from_bytes(open(os.path.join(base, "cards", name), "rb").read(28)[24:28], "little")
files = sorted((f for f in os.listdir(os.path.join(base, "cards")) if f.startswith("rec.wav")), key=lambda f: os.path.getsize(os.path.join(base, "cards", f)))
one = rec([f for f in files if rate(f) == 48000][-1])[0::2]   # the longest at its rate
check(max(map(abs, one)) <= .1001 and all(math.isfinite(v) for v in one), "the first card: nothing louder than the tone")
check(rms(one[-19200:-9600]) > .06, "the first card plays on alone", rms(one[-19200:-9600]))
two = rec([f for f in files if rate(f) == 44100][-1])[0::2]; mid = two[10 * 44100:10 * 44100 + 8820]
check(abs(rms(mid) - .0707) < .001 and beside(mid, 440, 44100) < .003, "the second card: the same tone, clean", [rms(mid), beside(mid, 440, 44100)])

print("%d checks, %d failed" % (len(results), results.count(False)))
sys.exit(1 if False in results else 0)
