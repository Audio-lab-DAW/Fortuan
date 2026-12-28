"""What belongs together is connected (27 Dec 2026).

    python3 tools/native-lab/nb_connect_check.py build/alengine build/albus [outdir]

Any machine; the engine on its null device, and albus for what an export would hold.
An effect hears its sidechain wherever it stands: on a track, in a Rack, in Serpent's loop, on the Master, and at the right time
behind effects that are late. A track silent by Mute or Solo is silent in its pre-fader sends too. A knob or a level inside a Rack
is a live value. "Plays on" and Chance are decided round by round, on every path, the same in every playback; an export plays round one.
"""
import json, os, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
src = open(os.path.join(HERE, "nb_loopseam_check.py")).read()   # its scene and engine helpers
g = {"__file__": os.path.join(HERE, "nb_loopseam_check.py")}; sys_argv = sys.argv; sys.argv = [sys.argv[0], exe, albus, out]
exec(compile(src[:src.index("SR, BPM = ")], "helpers", "exec"), g); g.update(SR=48000, BPM=120.0)
exec(compile(src[src.index("def wav_write"):src.index("TONE = ")] + src[src.index("def track"):src.index("EQ = ")], "helpers", "exec"), g)
wav_write, wav_read, engine, done, check, results = (g[k] for k in ("wav_write", "wav_read", "engine", "done", "check", "results"))
SR, FPB = 48000, 24000

def path(name): return os.path.join(out, name)
def put(name, nodes, inputs=None, master=(), bpm=120, secs=3):
    p = path(name + ".json")
    json.dump({"sr": SR, "bpm": bpm, "master": 1, "masterFx": [dict(x, id="m%d" % i) for i, x in enumerate(master)], "frames": int(SR * secs), "nodes": nodes,
               "inputs": inputs or {"@master": [{"from": n["id"]} for n in nodes]}}, open(p, "w")); return p
def audio(i, f, *fx, vol=1, **k): return dict({"id": i, "kind": "audio", "vol": vol, "pan": 0, "fx": [dict(x, id=i + str(n)) for n, x in enumerate(fx)], "aclips": [{"file": f, "at": 0, "off": 0, "dur": 3, "gain": 1}] if f else []}, **k)
def offline(name, *a, **k):
    p = put(name, *a, **k); r = subprocess.run([albus, p, path(name + ".wav")], capture_output=True, text=True)
    if r.returncode: print(r.stderr); return np.zeros((SR, 2))
    return wav_read(path(name + ".wav"))

t = np.arange(3 * SR) / SR
PAD = path("pad.wav"); wav_write(PAD, .3 * np.sin(2 * np.pi * 220 * t))
KICK = path("kick.wav"); wav_write(KICK, .9 * np.sin(2 * np.pi * 60 * t) * ((t % .5) < .12))
COMP = {"type": "comp", "p": {"threshold": -30, "ratio": 10, "attack": 1, "release": 60, "look": 0, "sc": {"on": True, "src": "kick"}}}
LATE = {"type": "eq", "p": {"lin": True}}
def rack(*fx, **p): return {"type": "ftrack", "p": dict({"ch": [{"id": "c", "g": 0, "pan": 0, "fx": [dict(x, id="r%d" % i) for i, x in enumerate(fx)]}], "out": 0}, **p)}
def serp(*fx): return {"type": "serp", "p": {"ch": [{"fx": [dict(x, id="s%d" % i) for i, x in enumerate(fx)]}]}}
KEY = audio("kick", KICK, vol=0)   # heard only by the ones that listen to it
def tap(c): return json.loads(json.dumps(c).replace('"src"', '"tap": "fx", "src"'))   # before the fader: the kick itself is not in the sum
C = tap(COMP)
def worst(a, b): n = min(len(a), len(b)); return float(np.abs(a[:n] - b[:n]).max())
def lag(a, b):
    n = 1 << 18; ea, eb = (np.abs(x[:, 0]) for x in (a, b)); ea, eb = ea - ea.mean(), eb - eb.mean()
    k = np.fft.irfft(np.fft.rfft(ea, n) * np.conj(np.fft.rfft(eb, n))); i = int(np.argmax(k)); return i if i < n // 2 else i - n

# ---- a sidechain is heard wherever the effect stands
JOBS = {"dry": ([audio("pad", PAD), KEY],), "track": ([audio("pad", PAD, C), KEY],), "rack": ([audio("pad", PAD, rack(C)), KEY],),
        "rack2": ([audio("pad", PAD, LATE, rack(C)), KEY],), "track2": ([audio("pad", PAD, LATE, C), KEY],), "rackin": ([audio("pad", PAD, rack(LATE, C)), KEY],),
        "serp0": ([audio("pad", PAD, serp()), KEY],), "serp1": ([audio("pad", PAD, serp(C)), KEY],), "serp2": ([audio("pad", PAD, serp(json.loads(json.dumps(C).replace('"kick"', '"none"')))), KEY],)}
with ThreadPoolExecutor(3) as ex:
    R = dict(zip(JOBS, ex.map(lambda k: offline(k, *JOBS[k]), JOBS)))
    M = dict(zip(("m0", "m1", "m2"), ex.map(lambda a: offline(a[0], [audio("pad", PAD), KEY], master=a[1]), (("m0", (C,)), ("m1", (LATE, C)), ("m2", (rack(LATE, C),))))))
ducked = worst(R["dry"], R["track"])
check(ducked > .1, "a compressor on a track hears its key", round(ducked, 3))
check(worst(R["track"], R["rack"]) < 1e-4, "in a Rack it does the same", worst(R["track"], R["rack"]))
check(worst(R["track2"], R["rack2"]) < 1e-4 and worst(R["track2"], R["rackin"]) < 1e-4, "also behind a late effect, on the track or in the Rack", [worst(R["track2"], R["rack2"]), worst(R["track2"], R["rackin"])])
check(worst(R["serp1"], R["serp2"]) > .01, "in Serpent's loop it hears its key", round(worst(R["serp1"], R["serp2"]), 3))
check(worst(R["track"], M["m0"]) < 1e-4, "on the Master it does what it does on the track", worst(R["track"], M["m0"]))
check(worst(R["track2"], M["m1"]) < 1e-4 and worst(R["track2"], M["m2"]) < 1e-4, "also behind a late effect, on the Master or in a Rack there", [worst(R["track2"], M["m1"]), worst(R["track2"], M["m2"])])

# ---- a track silent by Mute or Solo, and its send from before the fader
def sends(vol, hush): return ([dict(audio("pad", PAD, vol=vol), **({"hush": True} if hush else {})), {"id": "ret", "kind": "return", "vol": 1, "pan": 0, "fx": []}], {"@master": [{"from": "pad"}, {"from": "ret"}], "ret": [{"from": "pad", "send": .5, "pre": True}]})
a, b = offline("send0", *sends(0, False)), offline("send1", *sends(0, True))
check(abs(np.abs(a).max() - .15) < .02 and np.abs(b).max() < 1e-6, "fader down: the send from before it still sounds; silent by Mute or Solo: it is silent too", [float(np.abs(a).max()), float(np.abs(b).max())])
E = engine("mute"); E.cmd(cmd="edit", path=put("mute1", *sends(1, False), secs=60)); E.cmd(cmd="twobuf", on=True, aheadMs=40); E.cmd(cmd="play", beat=0, inMs=50); time.sleep(.5)
r = E.cmd(cmd="edit", path=put("mute2", *sends(0, True), secs=60)); time.sleep(.5); r2 = E.cmd(cmd="edit", path=put("mute3", *sends(1, False), secs=60)); time.sleep(.5); E.cmd(cmd="stop"); time.sleep(.1); done(E)
x = np.abs(wav_read(E.rec)[:, 0]); lv = np.array([x[i:i + 2400].max() for i in range(0, len(x) - 2400, 2400)]); on = np.nonzero(lv > .3)[0]; mid = lv[on[0]:on[-1] + 1]
check(r.get("way") == "values" and r2.get("way") == "values" and (mid < 1e-5).sum() >= 5, "muted while it plays: live values, all of it falls silent and comes back", {"ways": [r.get("way"), r2.get("way")], "silent": int((mid < 1e-5).sum())})

# ---- inside a Rack a knob, a level, a macro is a live value
VERB = {"type": "reverb", "p": {"mix": 100, "decay": 6}}
def racked(g=0, mix=100, m1=0): r = rack(dict(VERB, p=dict(VERB["p"], mix=mix)), m1=m1, mm=[{"d": "r0", "k": "decay", "m": 1, "lo": 0, "hi": 1, "s": [.2, 10, 0]}]); r["p"]["ch"][0]["g"] = g; return [audio("pad", PAD, r)]
E = engine("rk"); E.cmd(cmd="edit", path=put("rk0", racked(), secs=20)); E.cmd(cmd="play", beat=0); time.sleep(.2); w = [E.cmd(cmd="edit", path=put("rk%d" % i, racked(*v), secs=20)).get("way") for i, v in enumerate(((-6, 100, 0), (-6, 60, 0), (-6, 60, 50)), 1)]; done(E)
check(w == ["values"] * 3, "a level, a knob and a macro inside a Rack are live values: its echoes ring on", w)

# ---- "Plays on" and Chance, round by round. One beat = 0.25 s, a loop of 8; every note has a beat of its own
BPM, BEAT = 240, 12000
NOTES = [{}, {"cd": "1:2"}, {"cd": "2:2"}, {"cd": "first"}, {"cd": "!first"}, {"ch": .5, "cr": 1234567}, {"ch": .5, "cr": 987654321}, {"ch": .3, "cr": 4000000001, "cd": "2:3"}]
def plays(n, k):
    cd = n.get("cd", ""); u = 0xffffffff
    if cd == "first" and k or cd == "!first" and not k or ":" in cd and k % int(cd[2]) != int(cd[0]) - 1: return False
    if n.get("ch", 1) >= 1: return True
    h = ((n["cr"] ^ k) * 0x85ebca6b) & u; h ^= h >> 13; h = h * 0xc2b2ae35 & u; h ^= h >> 16; return h / 2 ** 32 < n["ch"]
def song(name, arp=False): return put(name, [{"id": "k", "kind": "midi", "vol": 1, "pan": 0, "fx": [{"type": "nvel", "id": "v", "p": {}}] if arp else [], "inst": {"preset": "pluck", "a": .001, "d": .05, "s": 0, "r": .02},
    "clips": [{"s": 0, "l": 8, "off": 0, "notes": [dict({"p": 60, "s": i, "l": .4, "v": .9}, **n) for i, n in enumerate(NOTES)]}]}], bpm=BPM, secs=30)
# the same notes start a Volume Shaper's curve (full at the start, silent a beat later): the tone is heard in the beats whose note plays
SHAPER = {"type": "ftvs", "p": {"trig": "note", "cyc": "1/4", "pts": [{"x": 0, "y": 1}, {"x": 1, "y": 0}], "tb": [dict({"b": i}, **n) if n else i for i, n in enumerate(NOTES)]}}
def shaped(name, master): return put(name, [audio("k", PAD, *([] if master else [SHAPER]))], bpm=BPM, secs=30, master=(SHAPER,) if master else ())
def heard(x, rounds):
    x = np.abs(x[:, 0]); s = max(200, int(np.argmax(x > .01))); lv = [[float(x[s + (r * 8 + i) * BEAT - 200:][:BEAT // 3].max(initial=0)) for i in range(8)] for r in range(rounds)]
    top = max(map(max, lv)); return [[v > .25 * top for v in r] for r in lv]
def run(name, two, live=False, arp=False, sel=None, shape=None):
    E = engine(name); E.cmd(cmd="project", path=song(name, arp) if shape is None else shaped(name, shape)); E.cmd(cmd="twobuf", on=two, aheadMs=40, **({"live": json.dumps([sel])} if sel else {}))
    if live: E.cmd(cmd="parts", list=json.dumps({"on": 1, "id": 1, "a": 0, "b": 8, "hold": []}))
    else: E.cmd(cmd="loop", on=True, a=0, b=8)
    E.cmd(cmd="play", beat=0, inMs=50); time.sleep(12.4); E.cmd(cmd="stop"); time.sleep(.1); done(E); return heard(wav_read(E.rec), 6)
want = [[plays(n, k) for n in NOTES] for k in range(6)]
RUNS = [("rd0", True), ("rd1", False), ("rd2", True, True), ("rd3", True, False, True), ("rd4", True, False, False, "k"),
        ("rd5", True, False, False, None, False), ("rd6", True, True, False, None, False), ("rd7", False, False, False, None, True)]
WHAT = ["ahead of time", "on one path", "as a Live part that repeats", "behind a note effect", "as a live track", "for a Volume Shaper that starts on them", "for a Volume Shaper in a Live part", "for a Volume Shaper on the Master"]
with ThreadPoolExecutor(5) as ex: R = list(ex.map(lambda r: run(*r), RUNS))
show = lambda m: " ".join("".join(".x"[v] for v in r) for r in m)
for r, what in zip(R, WHAT): check(r == want, "Plays on and Chance, six rounds, " + what, {"heard": show(r), "want": show(want)})
subprocess.run([albus, song("rdx"), path("rdx.wav")], capture_output=True); x = heard(wav_read(path("rdx.wav")), 1); check(x == want[:1], "an export plays the first round", show(x))
# ---- the Canon reads its melody round by round too: its second voice plays alone, in step with the track, which makes no sound of its own
MELODY = {"ph": [[8] + [v for i in range(8) for v in (i, .4, 60, .9)]], "sg": [0, 8, 0], "lk": [0, [v for i, n in enumerate(NOTES) if n for v in (i, n)]]}
def canon(name): return put(name, [{"id": "k", "kind": "midi", "vol": 1, "pan": 0, "fx": [{"type": "ncan", "id": "v", "p": {"on2": True, "sp2": "1", "lv2": 100, "thru": False, "cn": MELODY}}],
    "inst": {"preset": "pluck", "a": .001, "d": .05, "s": 0, "r": .02}, "clips": []}], bpm=BPM, secs=30)
def round_by_round(name, two):
    E = engine(name); E.cmd(cmd="project", path=canon(name)); E.cmd(cmd="twobuf", on=two, aheadMs=40); E.cmd(cmd="loop", on=True, a=0, b=8)
    E.cmd(cmd="play", beat=0, inMs=50); time.sleep(12.4); E.cmd(cmd="stop"); time.sleep(.1); done(E); return heard(wav_read(E.rec), 6)
with ThreadPoolExecutor(2) as ex: R = list(ex.map(round_by_round, ("cn0", "cn1"), (False, True)))
check(R == [want, want], "Plays on and Chance, six rounds, in the Canon's melody", {"heard": show(R[0]), "want": show(want)})

# ---- a note with a slide goes through Chord like any other
def chorded(name, **nex): return offline(name, [{"id": "k", "kind": "midi", "vol": 1, "pan": 0, "fx": [{"type": "chord", "id": "c", "p": {"notes": [0, 4, 7], "strum": 0, "vel": 85, "cp": "x"}}],
    "inst": {"preset": "pluck", "a": .001, "d": .5, "s": .5, "r": .02}, "clips": [{"s": 0, "l": 4, "off": 0, "notes": [dict({"p": 60, "s": 0, "l": 2, "v": .9}, **nex)]}]}])
a, b = chorded("ch0"), chorded("ch1", nex={"ps": [[0, 0], [1, 2]]})
check(np.abs(a).max() > .05 and worst(a, b) < 1e-6, "Chord makes its chord of a note with a slide too", [float(np.abs(a).max()), worst(a, b)])

# ---- six notes with a slide at once all sound to their end (there were four lanes, and the fifth note took one away)
def slides(name, ps): return offline(name, [{"id": "k", "kind": "midi", "vol": 1, "pan": 0, "fx": [], "inst": {"preset": "saw", "wave": "sine", "det": 0, "a": .01, "d": .1, "s": 1, "r": .02},
    "clips": [{"s": 0, "l": 6, "off": 0, "notes": [{"p": p, "s": i * .25, "l": 5, "v": .6, "nex": {"ps": [[0, 0], [1, 0]]}} for i, p in enumerate(ps)]}]}])
x = slides("sl6", (48, 55, 60, 64, 67, 71))[SR:2 * SR, 0]; f = np.abs(np.fft.rfft(x * np.hanning(SR))); lv = [float(f[int(round(440 * 2 ** ((p - 69) / 12))) - 3:][:7].max()) for p in (48, 55, 60, 64, 67, 71)]
check(min(lv) > .2 * max(lv), "six notes with a slide at once all sound", [round(v / max(lv), 2) for v in lv])
print("%d of %d checks passed" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
