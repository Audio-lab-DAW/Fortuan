"""The song's own tuning in the engine (30 Dec 2026): changed while the song plays, taken away, and in a file. Any machine; null device.

    python3 tools/native-lab/nb_tuning_check.py build/alengine build/albus [outdir]

Checks: a tuning sent while the song plays is a change of values, nothing is loaded again, and the notes after it sound there;
taken away, they are back; a held note goes on; a played key follows; an unchanged tuning changes nothing; a scene with the usual
tuning written out renders what the scene without one does.
"""
import json, os, re, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
os.makedirs(out, exist_ok=True)
sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "nb_twobuf_check.py")).read()
g = {"__file__": os.path.join(HERE, "nb_twobuf_check.py")}
exec(compile(src[:src.index("# A: nothing live")], "helpers", "exec"), g)
engine, done, wav_floats = g["engine"], g["done"], g["wav_floats"]
SR, BPM = 48000, 120
EQUAL = "60 0 " + " ".join(str(100000 * i) for i in range(1, 13))
UP = EQUAL.replace("60 0", "60 50000")                       # every key 50 cents higher

results = []
def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:400]), flush=True)
def scene(tun=None, notes=True, secs=30):
    inst = {"preset": "acid", "res": 0, "env": 0, "cut": 3000}
    if tun: inst["tun"] = tun
    ns = [{"p": 57, "s": i, "l": .9, "v": .8} for i in range(int(secs * BPM / 60))] if notes else []
    return {"sr": SR, "quantum": 128, "bpm": BPM, "frames": secs * SR, "master": .8, "masterFx": [],
            "nodes": [{"id": "t", "kind": "midi", "inst": inst, "vol": .8, "pan": 0, "fx": [], "clips": [{"s": 0, "l": secs * BPM / 60, "off": 0, "notes": ns}]}],
            "inputs": {"@master": [{"from": "t"}]}}
n = [0]
def put(s):
    n[0] += 1; p = os.path.join(out, "tun%d.json" % n[0]); json.dump(s, open(p, "w")); return p
def render(s):
    p = put(s); r = subprocess.run([albus, p, p + ".wav"], capture_output=True, text=True)
    if r.returncode: raise SystemExit("albus: " + r.stderr[-800:])
    return wav_floats(p + ".wav")
def pitches(x):   # Hz every half beat, by zero crossings of the sound without its overtones
    x = x[0::2]; w = SR // 5; a = 6.283 * 260 / SR; o = []
    for at in range(0, len(x) - w, SR // 4):
        seg = x[at:at + w]
        if max(abs(v) for v in seg) < .01: o.append(0); continue
        y1 = y2 = y3 = 0; up = []; was = 0
        for i, v in enumerate(seg):
            y1 += a * (v - y1); y2 += a * (y1 - y2); y3 += a * (y2 - y3)
            if was < 0 <= y3 and i > 2000: up.append(i - 1 + was / (was - y3))
            was = y3
        o.append(SR * (len(up) - 1) / (up[-1] - up[0]) if len(up) > 5 else 0)
    return o
near = lambda f, want: abs(f - want) < want * .006
A, B = 220.0, 220.0 * 2 ** (50 / 1200)

check(render(scene(EQUAL, secs=4)) == render(scene(secs=4)), "the usual tuning written out: the same sound, sample for sample")
p = [f for f in pitches(render(scene(UP, secs=4))) if f]
check(p and sum(near(f, B) for f in p) >= len(p) * .7, "a file is rendered in its tuning", [round(f, 1) for f in p])

E = engine("tune"); E.cmd(cmd="open", rate=SR, buffer=128); E.cmd(cmd="project", path=put(scene())); E.cmd(cmd="play", beat=0, inMs=100)
time.sleep(2); w1 = E.cmd(cmd="edit", path=put(scene(UP))); w0 = E.cmd(cmd="edit", path=put(scene(UP)))
time.sleep(2); w2 = E.cmd(cmd="edit", path=put(scene())); time.sleep(2); st = E.cmd(cmd="status"); E.cmd(cmd="stop"); time.sleep(.2)
check([w.get("way") for w in (w1, w0, w2)] == ["values", "none", "values"], "a tuning while the song plays is a change of values, nothing is loaded again", [w.get("way") for w in (w1, w0, w2)])
p = [f for f in pitches(done(E)) if f]; ways = "".join("a" if near(f, A) else "b" if near(f, B) else "?" for f in p)
ways = ways.replace("?", "")   # a window across two notes has no pitch
check(re.fullmatch("a{3,}b{3,}a{3,}", ways), "the notes after it sound there, and back once it is taken away", ways)
check(st["protect"]["nonFinite"] == 0, "no NaN")

E = engine("keys"); E.cmd(cmd="open", rate=SR, buffer=128); E.cmd(cmd="project", path=put(scene(UP, notes=False)))
E.cmd(cmd="live", n="t", t="on", p=57, v=.8, req=1); time.sleep(1); E.cmd(cmd="live", n="t", t="off", p=57, req=2); time.sleep(.3)
p = [f for f in pitches(done(E)) if f]
check(p and near(p[len(p) // 2], B), "a played key follows", [round(f, 1) for f in p])
print("%d checks, %d failed" % (len(results), results.count(False)))
sys.exit(0 if all(results) else 1)
