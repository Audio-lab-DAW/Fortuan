#!/usr/bin/env python3
"""Tracks that hold notes and audio together (27 Dec 2026): a node with an instrument may have "aclips" too.

    python3 tools/native-lab/nb_mixed_check.py build/alengine build/albus [outdir]

The audio clips join right behind the instrument, before the devices, as late as the instrument is. Checks: a mixed track is the
sum of a track with the notes and one with the audio, sample for sample, also behind a filter; an instrument with a latency (Acid, 20
frames) keeps the two together; a bypassed instrument leaves the audio; an instrument that listens plays beside the clips unless the
scene says "ain"; a launch gives the track both lists, one with notes alone takes its audio away, neither reloads the song.
"""
import json, math, os, random, struct, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
os.makedirs(out, exist_ok=True)
sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
Engine, wav_floats = g["Engine"], g["wav_floats"]

res = []
def check(ok, what, x=None):
    res.append(bool(ok)); print(("ok   " if ok else "FAIL ") + what + ("" if x is None else "  " + json.dumps(x)[:300]), flush=True)

SR, BPM, SECS = 48000, 120, 3
def wav(name, L):
    p = os.path.join(out, name); data = struct.pack("<%df" % (2 * len(L)), *[v for v in L for _ in (0, 1)])
    open(p, "wb").write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32) + b"data" + struct.pack("<I", len(data)) + data)
    return p
rnd = random.Random(3)
tone = wav("tone.wav", [0.2 * math.sin(2 * math.pi * 330 * i / SR) + 0.02 * (rnd.random() - .5) for i in range(SR * 2)])
click = wav("click.wav", [0.5 if i == 0 else 0.0 for i in range(SR)])
NOTES = [{"s": 0, "l": 16, "off": 0, "notes": [{"p": 57 + k * 3, "s": k * .5, "l": .4, "v": .8} for k in range(8)]}]
def audio(f=tone, at=1.0, dur=1.2): return [{"file": f, "at": at, "off": 0.1 if f == tone else 0, "dur": dur, "gain": .7, **({} if f == click else {"fi": .01, "fo": .05})}]
def node(id="a", **k): return dict({"id": id, "kind": "midi" if "inst" in k else "audio", "vol": .8, "pan": .2, "fx": []}, **k)
def render(name, nodes, secs=SECS):
    sc = {"sr": SR, "quantum": 128, "bpm": BPM, "frames": SR * secs, "master": 1, "masterFx": [], "nodes": nodes, "inputs": {"@master": [{"from": n["id"]} for n in nodes]}}
    j, w = os.path.join(out, name + ".json"), os.path.join(out, name + ".wav"); json.dump(sc, open(j, "w"))
    r = subprocess.run([albus, j, w], capture_output=True, text=True)
    if r.returncode: print("FAIL albus %s: %s" % (name, r.stderr[-300:])); sys.exit(1)
    return list(wav_floats(w))
def gap(a, b): return max(abs(x - y) for x, y in zip(a, b))
def peak(a): return max(abs(x) for x in a)
def plus(a, b): return [x + y for x, y in zip(a, b)]

PAD = {"preset": "pad"}
for name, inst, fx, tol in (("plain", PAD, [], 1e-6), ("filter", PAD, [{"id": "f1", "type": "filter", "on": True, "p": {"freq": 900}}], 2e-5), ("late", {"preset": "acid"}, [], 1e-6)):
    both = render(name + "-both", [node(inst=inst, clips=NOTES, aclips=audio(), fx=fx)])
    n = render(name + "-notes", [node(inst=inst, clips=NOTES, fx=fx)])
    a = render(name + "-audio", [node(aclips=audio(), fx=fx)])
    # alone, the audio has no latency to wait for: beside an instrument the whole track is that much later (the graph lines tracks up)
    two = render(name + "-two", [node(inst=inst, clips=NOTES, fx=fx), node("b", aclips=audio(), fx=fx)])
    check(peak(n) > .01 and peak(a) > .01, name + ": both parts are heard on their own", [peak(n), peak(a)])
    check(gap(both, two) < tol, name + ": notes and audio on one track are the sum of two tracks", gap(both, two))
    empty = render(name + "-empty", [node(inst=inst, clips=NOTES, aclips=[], fx=fx)])
    check(empty == n, name + ": an empty list of audio changes nothing")
byp = render("byp", [node(inst=dict(PAD, byp=True), clips=NOTES, aclips=audio())]); alone = render("alone", [node(aclips=audio())])
check(gap(byp, alone) < 1e-6, "a bypassed instrument: the audio plays on", gap(byp, alone))
eff = {"preset": "rmat", "mode": "Effect", "shape": "Bar", "knote": 48, "mix": 100}
beside = render("beside", [node(inst=eff, clips=[], aclips=audio(click, 0, .5))]); fed = render("fed", [node(inst=eff, clips=[], aclips=audio(click, 0, .5), ain=True)])
check(peak(beside[:200]) > .1 and peak(beside[SR // 5 * 2:SR]) < 1e-4, "an instrument that listens plays beside the clips", [peak(beside[:200]), peak(beside[SR // 5 * 2:SR])])
check(peak(fed[SR // 5 * 2:SR]) > 1e-4, "with \"ain\" it plays them", peak(fed[SR // 5 * 2:SR]))

# the running engine: a launch with both lists, then one with notes alone
p = os.path.join(out, "live.json")
N1 = node(inst=PAD, clips=[{"s": 0, "l": 64, "off": 0, "notes": []}]); json.dump({"sr": SR, "quantum": 128, "bpm": BPM, "frames": SR * 30, "master": 1, "masterFx": [], "nodes": [N1], "inputs": {"@master": [{"from": "a"}]}}, open(p, "w"))
g["REC"] = os.path.join(out, "live.wav")
E = Engine(); time.sleep(.2); E.cmd(cmd="open", rate=SR, buffer=128); r = E.cmd(cmd="project", path=p); check(r.get("ok"), "the song loads")
loads = E.cmd(cmd="status").get("projectLoads", 0); E.cmd(cmd="play", beat=0); t0 = time.time()
long = wav("long.wav", [0.3 * math.sin(2 * math.pi * 220 * i / SR) for i in range(SR * 8)])
a = E.cmd(cmd="clips", n="a", node=json.dumps({"clips": N1["clips"], "aclips": [{"file": long, "at": 2, "off": 0, "dur": 8, "gain": 1}]}), at=2)
while time.time() - t0 < 2.5: time.sleep(.02)
b = E.cmd(cmd="clips", n="a", node=json.dumps({"clips": N1["clips"]}), at=6)
while time.time() - t0 < 4: time.sleep(.02)
st = E.cmd(cmd="status"); E.cmd(cmd="stop"); time.sleep(.2); E.cmd(cmd="quit"); time.sleep(.5)
check(a.get("ok") and a.get("audioClips") == 1, "a launch gives an instrument track audio", a)
check(b.get("ok"), "a launch with notes alone is taken", b)
check(st.get("projectLoads", 0) == loads, "without a reload")
rec = list(wav_floats(g["REC"]))[::2]; on = [i for i in range(0, len(rec), 480) if peak(rec[i:i + 480]) > .05]
heard = (on[-1] - on[0]) / SR if on else 0
check(abs(heard - 2) < .06, "the audio is heard from beat 2 to beat 6", heard)
print("nb_mixed_check: %d/%d" % (sum(res), len(res)))
sys.exit(0 if all(res) else 1)
