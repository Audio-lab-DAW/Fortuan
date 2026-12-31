"""Detail inside the song (31 Dec 2026, thalamus/parts/detail.inc, core/dev_detail.h): the detail sliders as a device, played from a
render that is made from the playhead on. Any machine; the engine on its null device. CI runs it, also under TSan.

    python3 tools/native-lab/nb_detail_check.py build/alengine build/albus build/aldetailcheck [outdir]

Checks: with every dial at 0 the song is untouched, bit for bit; an export has exactly what the sliders of Upsample File make of the
same sound (aldetailcheck --file), on a track, behind devices that look ahead, on the Master and with one device behind another;
playing is the export; a dial turned while it plays is heard; an edit in front of the device takes the render away at once and Undo
brings it back; a fader does not; nothing late, no NaN.
"""
import copy, json, os, subprocess, sys, tempfile, time
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus, tool = sys.argv[1:4]
out = os.path.abspath(sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "nb_autofreeze_check.py")).read()
g = {"__file__": os.path.join(HERE, "nb_autofreeze_check.py")}
exec(compile(src[:src.index("# the song without devices")], "helpers", "exec"), g)
engine, scene, SLOW, SAN, SR, BPM, FPB, put, wav, node, db, rms, passes, against, check, results = (g[k] for k in "engine scene SLOW SAN SR BPM FPB put wav node db rms passes against check results".split())
results.clear()

song = copy.deepcopy(scene); song["nodes"] = [n for n in song["nodes"] if n["id"] in ("kick", "acid", "loop")]
song["inputs"] = {"@master": [{"from": n["id"]} for n in song["nodes"]]}; song["masterFx"] = []; song["master"] = 1
node(song, "loop")["vol"] = 1
D = lambda i="dt", **p: {"type": "detail", "id": i, "p": dict({"_nbid": i, "cla": 0, "sha": 0, "air": 0, "tex": 0, "war": 0, "cru": 0}, **p)}   # a dial left out would stand at its default
FULL = dict(cla=100, sha=150, air=100, tex=80, war=60, cru=100)
LIN = {"type": "eq", "id": "lq", "p": {"lin": True, "b": []}}
LIM = {"type": "limit", "id": "lm", "p": {"look": 5, "ceil": -1, "gain": 3}}
def solo(s, i): s = copy.deepcopy(s); s["nodes"] = [node(s, i)]; s["inputs"] = {"@master": [{"from": i}]}; return s
def fx(s, i, *d):
    s = copy.deepcopy(s)
    if i == "@master": s["masterFx"] = list(d)
    else: node(s, i)["fx"] = list(d)
    return s
def sliders(x, **k):   # the whole sound through dsp/al_detail.h, as Upsample File does it
    n = len(x)
    while n and np.abs(x[n - 1]).max() < 3e-6: n -= 1
    a, b = os.path.join(out, "in.f32"), os.path.join(out, "out.f32"); x[:n].astype("<f4").tofile(a)
    subprocess.run([tool, "--file", a, b, str(SR)] + [str(k.get(q, 0) / 100) for q in ("cla", "sha", "air", "tex", "war", "cru")], check=True)
    y = np.zeros_like(x); y[:n] = np.fromfile(b, "<f4").reshape(-1, 2); return y
class Song:
    def __init__(self, name, s):
        self.E = engine(name); self.E.cmd(cmd="open", rate=SR, buffer=128); self.r = self.E.cmd(cmd="project", path=put(s)); self.E.cmd(cmd="twobuf", on=True, aheadMs=40)
    def make(self):   # until everything is recorded and rendered
        a = []
        for _ in range(200):
            r = self.E.cmd(cmd="detail", timeout=60); a.append(r)
            if r.get("idle") or r.get("dirty") or not r.get("ok"): break
            if r.get("busy"): time.sleep(0.05)
        self.wait(); return a
    def wait(self):
        for _ in range(400):
            if all(d["ready"] == 1 for d in self.state() if d["recorded"]): return
            time.sleep(0.02)
    def state(self): return self.E.cmd(cmd="detail", state=True)["devices"]
    def play(self, beat, secs): self.E.cmd(cmd="play", beat=beat, inMs=60); time.sleep(secs * SLOW)
    def stop(self): self.E.cmd(cmd="stop"); time.sleep(0.25)
    def edit(self, s): return self.E.cmd(cmd="edit", path=put(s))
    def end(self): self.E.cmd(cmd="close"); self.E.cmd(cmd="quit"); self.E.p.wait(20); return wav(self.E.rec)
X = Song("x", song); count = [0]
def export(s, a=0, b=8 * SR / FPB):
    count[0] += 1; p = os.path.join(out, "x%d.wav" % count[0]); r = X.E.cmd(cmd="bounce", scene=put(s), out=p, **{"from": a, "to": b}, rate=SR, auto="[]", timeout=60)
    if not r.get("ok"): raise SystemExit("export: " + json.dumps(r))
    return wav(p), r
off = lambda y, z: db(rms(y - z) / max(rms(z), 1e-9))   # how far apart, under the sound

# 1: exports
loop = fx(solo(song, "loop"), "loop"); dry, _ = export(loop)
z, _ = export(fx(loop, "loop", D())); check(np.array_equal(z, dry), "every dial at 0: the export is untouched, bit for bit")
wet, r = export(fx(loop, "loop", D(**FULL))); y = sliders(dry, **FULL); part = off(wet, dry)
check(part > -40 and "detailMissing" not in r, "with the dials up the export has more in it", part)
check(off(wet, y) < -90, "and it is what Upsample File's sliders make of the same sound", off(wet, y))
half, _ = export(fx(loop, "loop", D(amt=50, **FULL))); check(off(half, (dry + y) / 2) < -90, "Amount 50 is half of it", off(half, (dry + y) / 2))
tail, _ = export(fx(loop, "loop", D(**FULL)), 3, 9); k = int(round(3 * FPB)); w = wet[k:k + len(tail)]; check(off(tail[SR // 2:len(w)], w[SR // 2:]) < -60, "a part of the song has the same as in the whole", off(tail[SR // 2:len(w)], w[SR // 2:]))
d2, _ = export(fx(loop, "loop", LIN, LIM)); w2, _ = export(fx(loop, "loop", LIN, LIM, D(**FULL)))
check(off(w2, sliders(d2, **FULL)) < -80, "behind a linear phase EQ and a look-ahead", off(w2, sliders(d2, **FULL)))
m0, _ = export(fx(song, "@master", LIN)); m1, _ = export(fx(song, "@master", LIN, D(**FULL))); check(off(m1, sliders(m0, **FULL)) < -75, "on the Master", off(m1, sliders(m0, **FULL)))
e = np.abs(m1 - sliders(m0, **FULL))[:960].max(); check(e < 1e-4, "the first attack of the song has all of it, no fade", float(e))
two = fx(fx(song, "loop", D("d1", **FULL)), "@master", D("d2", sha=100)); t0, _ = export(fx(two, "@master")); t1, _ = export(two)
check(off(t1, sliders(t0, sha=100)) < -80, "a device on the Master hears the one on a track", off(t1, sliders(t0, sha=100)))

# 2: playing
song["master"] = loop["master"] = .3   # quiet: the live output is held under full scale, an export is not
calm = copy.deepcopy(song); calm["nodes"] = [n for n in calm["nodes"] if n["id"] != "acid"]; calm["inputs"] = {"@master": [{"from": n["id"]} for n in calm["nodes"]]}   # the acid's oscillator runs on: every Play is another sound
live = fx(fx(calm, "loop", LIN, LIM, D("d1", **FULL)), "@master", D("d2", sha=100)); full, _ = export(live); bare, _ = export(fx(fx(live, "loop", LIN, LIM), "@master"))
S = Song("p", live); check(not any(d["recorded"] for d in S.state()), "nothing is recorded by itself")
S.play(0, 1.5); S.stop(); t = time.time(); a = S.make(); st = S.state()
check([x.get("made") for x in a if x.get("made")] == [1, 1] and all(d["ready"] == 1 for d in st), "recorded one behind the other, then rendered", {"s": round(time.time() - t, 2), "state": st})
S.play(0, 3.0); S.stop(); S.play(5, 2.0); S.stop()
knob = lambda **p: S.E.cmd(cmd="params", seq=1, list=json.dumps([{"n": "loop", "k": "fx", "d": "d1", "p": p}]))
S.play(0, 0.3); knob(sha=0, cla=0, air=0, tex=0, war=0); time.sleep(.6); SLOW > 1 and S.wait(); st = {d["id"]: d for d in S.state()}; S.stop()
check(st["d1"]["recorded"] and st["d1"]["ready"] == 1 and not st["d2"]["recorded"], "a dial renders again while it plays; the Master's recording, made with the old one, goes", st)
r = S.E.cmd(cmd="detail"); check(r.get("dirty"), "the scene is asked for", r)
S.edit(live); st = S.state(); check(all(d["recorded"] for d in st), "Undo: both are back", st); S.wait()
S.E.cmd(cmd="params", seq=2, list=json.dumps([{"n": "loop", "k": "vol", "v": .5}])); st = {d["id"]: d["recorded"] for d in S.state()}; check(st == {"d1": True, "d2": False}, "a fader behind the device leaves its recording", st)
S.edit(live); S.play(0, .8); S.E.cmd(cmd="params", seq=3, list=json.dumps([{"n": "loop", "k": "fx", "i": 1, "p": {"gain": 6}}])); st = [d["recorded"] for d in S.state()]; time.sleep(.3); S.stop()
check(st == [False, False], "a knob in front of it takes the render away at once", st)
S.edit(live); S.play(0, .3); s1 = S.E.cmd(cmd="status"); S.stop(); check(SAN or (s1["twoBuf"]["late"] == 0 and s1["protect"]["nonFinite"] == 0), "nothing late, no NaN", s1["twoBuf"]["late"])
rec = passes(S.end())
if not SAN:
    d = against(rec[0], bare); check(d[0] < -60, "before it is recorded the sound passes untouched", d)
    d = against(rec[1], full); e = against(rec[1], bare); check(d[0] < -60 and d[1] > 2.4 and e[0] > d[0] + 20, "playing is the export", [d, e])
    d = against(rec[2], full, int(5 * FPB)); check(d[0] < -40, "from the middle too", d)

# 3: a loop, and a dial in the hand
one = fx(loop, "loop", D("d3", sha=200, cla=100)); w, _ = export(one); S = Song("l", one); S.make(); S.E.cmd(cmd="loop", on=True, a=3, b=5); S.play(0, 4.5); S.stop(); S.E.cmd(cmd="loop", on=False)
S.play(3.5, .2)
for k in range(20): S.E.cmd(cmd="params", seq=10 + k, list=json.dumps([{"n": "loop", "k": "fx", "d": "d3", "p": {"cla": 100 + 5 * k, "sha": 200 - 8 * k}}])); time.sleep(.025)
time.sleep(.3); S.stop(); rec = passes(S.end())
if not SAN:
    big = lambda x: float(np.abs(np.diff(x, axis=0)).max()); check(big(rec[0]) < 1.1 * big(w) + .01 and big(rec[-1]) < 1.1 * big(w) + .01, "no click round a loop, nor while a dial moves", [round(big(v), 3) for v in (rec[0], rec[-1], w)])
X.end(); bad = sum(1 for r in results if not r[0]); print("%d ok, %d failed" % (len(results) - bad, bad)); sys.exit(bad > 0)
