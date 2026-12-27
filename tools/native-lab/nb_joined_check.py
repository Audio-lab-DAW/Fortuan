#!/usr/bin/env python3
"""Audio clips that already hold the track's effects, or its fader and pan too (27 Dec 2026): "join" 1 and 2 of an "aclips" entry.

    python3 tools/native-lab/nb_joined_check.py build/alengine build/albus [outdir]

A bounce that turns a clip around stays on its track, so what it holds must not be heard twice. Checks: a clip with "join" 1 passes
the devices and still gets the track's own Width, fader and pan; one with 2 passes the fader and pan too, and a muted track mutes
it; both arrive on the same frame as the track's other sound, also with an instrument and a device that are late; a sound bounced
with the effects and played back with "join" is the sound of the track before; a launch that brings the first such clip works.
"""
import json, math, os, random, struct, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
os.makedirs(out, exist_ok=True)
sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
wav_floats = g["wav_floats"]

res = []
def check(ok, what, x=None):
    res.append(bool(ok)); print(("ok   " if ok else "FAIL ") + what + ("" if x is None else "  " + json.dumps(x)[:300]), flush=True)

SR, SECS = 48000, 3
def wav(name, L, R=None):
    R = R or L; p = os.path.join(out, name); data = struct.pack("<%df" % (2 * len(L)), *[v for lr in zip(L, R) for v in lr])
    open(p, "wb").write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32) + b"data" + struct.pack("<I", len(data)) + data)
    return p
rnd = random.Random(3)
tone = wav("tone.wav", [0.2 * math.sin(2 * math.pi * 330 * i / SR) + 0.02 * (rnd.random() - .5) for i in range(SR * 2)])
click = wav("click.wav", [0.5 if i == 0 else 0.0 for i in range(SR)])
NOTES = [{"s": 0, "l": 16, "off": 0, "notes": [{"p": 57 + k * 3, "s": k * .5, "l": .4, "v": .8} for k in range(8)]}]
def audio(f=tone, at=1.0, dur=1.2, **k): return [dict({"file": f, "at": at, "off": 0, "dur": dur, "gain": 1}, **k)]
def node(id="a", **k): return dict({"id": id, "kind": "midi" if "inst" in k else "audio", "vol": .8, "pan": .2, "fx": []}, **k)
def render(name, nodes, secs=SECS):
    sc = {"sr": SR, "quantum": 128, "bpm": 120, "frames": SR * secs, "master": 1, "masterFx": [], "nodes": nodes, "inputs": {"@master": [{"from": n["id"]} for n in nodes]}}
    j, w = os.path.join(out, name + ".json"), os.path.join(out, name + ".wav"); json.dump(sc, open(j, "w"))
    r = subprocess.run([albus, j, w], capture_output=True, text=True)
    if r.returncode: print("FAIL albus %s: %s" % (name, r.stderr[-300:])); sys.exit(1)
    return list(wav_floats(w))
def gap(a, b): return max(abs(x - y) for x, y in zip(a, b))
def peak(a): return max(abs(x) for x in a)
def plus(a, b): return [x + y for x, y in zip(a, b)]
def first(a): return next((i // 2 for i, v in enumerate(a) if abs(v) > .05), -1)

FILT = {"id": "f1", "type": "filter", "on": True, "p": {"freq": 900}}
OWN = {"id": "@own", "type": "util", "p": {"gain": -6, "width": 100}}
LATE = {"id": "l1", "type": "limit", "on": True, "p": {"ceil": 0, "look": 5}}
ACID = {"preset": "acid"}

plain = render("plain", [node(aclips=audio())])
check(gap(render("j1", [node(aclips=audio(join=1), fx=[FILT])]), plain) < 1e-6, "behind the effects: the filter is passed by, fader and pan are not")
check(gap(render("j1own", [node(aclips=audio(join=1), fx=[FILT, OWN])]), render("own", [node(aclips=audio(), fx=[OWN])])) < 1e-6, "behind the effects: the track's own gain and width still count")
flat = render("flat", [node(aclips=audio(), vol=1, pan=0)])
after = render("j2", [node(aclips=audio(join=2), fx=[FILT, OWN])])
raw = [v for i, v in enumerate(wav_floats(tone))]
at = SR // 2
check(max(abs(after[2 * (at + i)] - raw[2 * i]) for i in range(SR // 2)) < 1e-6, "behind the fader: the sound is the file's own")
check(peak(render("j2mute", [node(aclips=audio(join=2), vol=0)])) == 0, "behind the fader: a muted track is silent")
# in step with the track's own sound, whatever is late there
for name, inst in (("no instrument", None), ("late instrument", ACID)):
    k = {"inst": inst, "clips": []} if inst else {}
    t = [first(render("late%d%s" % (j, name[:2]), [node(aclips=audio(click, join=j), vol=1, pan=0, fx=[LATE], **k), node("b", inst=ACID, clips=NOTES, vol=0)])) for j in (0, 1, 2)]
    check(t[0] >= SR // 2 and t[0] == t[1] == t[2], name + ", a device that looks ahead: all three start together", t)
# the round trip: bounced with the effects (with the fader), played back on the same track beside its other notes
fx = [FILT, LATE]
want = render("rt", [node(inst=ACID, clips=NOTES, fx=fx)])
for j, n in ((1, node(inst=ACID, clips=NOTES, fx=fx, vol=1, pan=0)), (2, node(inst=ACID, clips=NOTES, fx=fx))):
    s = render("rt%d" % j, [n])   # (1: a stereo sound passes a pan at the middle unchanged)
    f = wav("rt%d-take.wav" % j, s[0::2], s[1::2]); lat = render("rt%d-back" % j, [node(inst=ACID, clips=[], fx=fx, aclips=audio(f, 0, 3, join=j))])
    off = min(range(0, 600), key=lambda d: sum(abs(lat[2 * (i + d)] - want[2 * i]) for i in range(20000, 24000, 7)))
    check(gap(lat[2 * off:], want[:len(want) - 2 * off]) < 2e-6 and peak(want) > .01, "bounced (%d) and played back: the same sound" % j, {"gap": gap(lat[2 * off:], want[:len(want) - 2 * off]), "late": off})
# the running engine: the first such clip comes with a launch. Nothing is late behind the filter, so it goes without a reload; behind
# a device that is late the track has no line for it yet, and the engine asks for the song
Engine = g["Engine"]; g["REC"] = os.path.join(out, "live.wav")
for name, dev, ok in (("nothing late", FILT, True), ("a late device", LATE, False)):
    p = os.path.join(out, "live.json"); n = node(aclips=audio(tone, 0, .2), fx=[dev])
    json.dump({"sr": SR, "quantum": 128, "bpm": 120, "frames": SR * 30, "master": 1, "masterFx": [], "nodes": [n], "inputs": {"@master": [{"from": "a"}]}}, open(p, "w"))
    E = Engine(); time.sleep(.2); E.cmd(cmd="open", rate=SR, buffer=128); r = E.cmd(cmd="project", path=p); E.cmd(cmd="play", beat=0)
    a = E.cmd(cmd="clips", n="a", node=json.dumps({"aclips": audio(tone, 1, 1, join=1)}), at=1); time.sleep(1.5)
    E.cmd(cmd="stop"); E.cmd(cmd="quit"); time.sleep(.5)
    check(r.get("ok") and bool(a.get("ok")) == ok and (ok or a.get("reload")), "a launch with the first such clip, " + name, a)
    if ok: check(.17 < peak(list(wav_floats(g["REC"]))[SR * 6 // 5:]) < .3, "and it is heard past the filter")
print("%d of %d ok" % (sum(res), len(res))); sys.exit(0 if all(res) else 1)
