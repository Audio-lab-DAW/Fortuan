"""A track or a group to speakers of its own in 421Thalamus (np_buses.h, docs/native-ui/speaker-setups.md, stage 2): it leaves left
and right, arrives at its speakers in time with the rest, and comes back when its speaker is gone. Any machine; the engine on a
null device with four outputs, a song of four tones (a 300 Hz, b 500 Hz, c 700 Hz in a group, d 300 Hz like a).

    python3 tools/native-lab/np_speaker_tracks_check.py build/alengine build/albus [outdir]
"""
import json, math, os, struct, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
base = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp())
SR, CH, results = 48000, 4, []
out = os.path.join(base, "tracks"); os.makedirs(out, exist_ok=True)

def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:400]), flush=True)
def wav_write(path, hz, amp, seconds=40):
    v = [amp * math.sin(2 * math.pi * hz * i / SR) for i in range(SR)] * seconds   # a whole number of turns a second
    data = struct.pack('<%df' % (2 * len(v)), *[x for x in v for _ in (0, 1)])
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32) + b'data' + struct.pack('<I', len(data)) + data)
for name, hz in (("t300", 300), ("t500", 500), ("t700", 700)): wav_write(os.path.join(out, name + ".wav"), hz, .1)
def node(id, wav, kind="audio"): return {"id": id, "kind": kind, "vol": 1, "pan": 0, "fx": [], **({"in": os.path.join(out, wav + ".wav")} if wav else {})}
scene = {"sr": SR, "quantum": 128, "bpm": 120, "frames": SR * 40, "master": 1, "masterFx": [],
         "nodes": [node("a", "t300"), node("b", "t500"), node("c", "t700"), node("g", None, "group"), node("d", "t300")],
         "inputs": {"@master": [{"from": "a"}, {"from": "b"}, {"from": "g"}, {"from": "d"}], "g": [{"from": "c"}]}}
sp = os.path.join(out, "scene.json"); json.dump(scene, open(sp, "w"))

for f in os.listdir(out):
    if f.startswith("rec.wav"): os.remove(os.path.join(out, f))
os.environ.update(AL_NULL_OUT_CH=str(CH), AL_NULL_RECORD_ALL="1"); sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
E = g["Engine"](); time.sleep(.2)
check(E.cmd(cmd="open", rate=SR, buffer=256).get("ok"), "the device opens")
t0 = time.time(); marks = {}
def mark(name): time.sleep(1.3); marks[name] = time.time() - t0   # the last second before it is looked at
def sp_(id, ch, l=1, r=1, buses=()): return {"id": id, "uid": "", "ch": ch, "l": l, "r": r, "db": 0, "ms": 0, "buses": [{"b": b, "l": x, "r": y} for b, x, y in buses]}
def speakers(v): return E.cmd(cmd="speakers", list=json.dumps(v))
def routes(v): return E.cmd(cmd="speakerroutes", list=json.dumps([{"track": t, "bus": b} for t, b in v]))
p = E.cmd(cmd="project", path=sp); check(p.get("ok"), "the song loads", p)
bad = [E.cmd(cmd="speakerroutes", list=json.dumps([{"track": "a", "bus": 9}])), E.cmd(cmd="speakerroutes", list=json.dumps([{"track": "a", "bus": 0}, {"track": "a", "bus": 1}])),
       speakers([dict(sp_("x", 0), buses=[{"b": 7}])])]
check(all(b.get("ok") is False for b in bad), "what makes no sense is refused", [b.get("error") for b in bad])
check(E.cmd(cmd="play", beat=0).get("ok"), "it plays"); mark("plain")
r = routes([("b", 0), ("c", 1), ("nobody", 2)])
check([x["state"] for x in r.get("routes", [])] == ["routed", "in a group", "not in the song"], "a track goes to a bus; one inside a group or not in the song is named", r)
mark("nospeaker")
routes([("b", 0), ("d", 1), ("g", 2)])
# 1: left. 2: right. 3: nothing of left and right, all of bus 0 (b) and bus 2 (the group). 4: left, and d from its bus on top
ALL = [sp_("1", 0, 1, 0), sp_("2", 1, 0, 1), sp_("3", 2, 0, 0, [(0, .5, .5), (2, .5, .5)]), sp_("4", 3, 1, 0, [(1, 1, 0)])]
check(speakers(ALL).get("ok"), "four speakers, two of them with a share of a bus"); mark("routed")
speakers(ALL[:2] + ALL[3:]); mark("gone")
p = E.cmd(cmd="project", path=sp); check(p.get("ok"), "the song is sent again while it plays"); speakers(ALL); mark("again")
r = routes([]); check(r.get("ok") and r["routes"] == [], "no routes again"); mark("none")
E.cmd(cmd="stop"); time.sleep(.4); E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(5); check(E.p.returncode == 0, "and it quits")

one = g["wav_floats"](os.path.join(out, "rec.wav")); ch = [one[k::CH] for k in range(CH)]
def amp(v, hz):
    w = 2 * math.pi * hz / SR; a = 2 * sum(x * math.cos(w * i) for i, x in enumerate(v)) / len(v); b = 2 * sum(x * math.sin(w * i) for i, x in enumerate(v)) / len(v)
    return math.hypot(a, b)
def tones(name):   # each output's 300, 500 and 700 Hz in the half second that ends half a second before the mark
    a = int((marks[name] - 1.0) * SR); return [[round(amp(c[a:a + SR // 2], hz), 4) for hz in (300, 500, 700)] for c in ch]
P = tones("plain"); A, B, C = P[0]   # a and d together, b, the group
check(A > .05 and B > .02 and C > .02 and P[0] == P[1] and P[2] == [0, 0, 0] and P[3] == [0, 0, 0], "plain: all four tones left and right", P)
near = lambda x, y: abs(x - y) < .002
T = tones("nospeaker"); check(all(near(T[0][k], P[0][k]) for k in range(3)) and T[2] == [0, 0, 0], "a bus without a speaker: its track stays in left and right", T)
T = tones("routed")
check(near(T[0][0], A / 2) and T[0][1] < .001 and T[0][2] < .001 and T[0] == T[1], "routed: b, the group and d have left the left and right speakers", T[:2])
check(T[2][0] < .001 and near(T[2][1], B) and near(T[2][2], C), "speaker 3 plays b and the group alone, as loud as they were", T[2])
check(near(T[3][0], A) and T[3][1] < .001 and T[3][2] < .001, "speaker 4: a from the left and d from its bus add up: to the sample in time", T[3])
T = tones("gone")
check(near(T[0][1], B) and near(T[0][2], C) and near(T[0][0], A / 2) and T[2] == [0, 0, 0] and near(T[3][0], A) and near(T[3][1], B) and T[1] == T[0], "speaker 3 gone: b and the group are back in left and right, d stays where it is", T)
T = tones("again"); check(near(T[2][1], B) and near(T[2][2], C) and near(T[3][0], A) and T[0][1] < .001, "after the song was sent again: as before", T)
T = tones("none"); check(all(near(T[0][k], P[0][k]) for k in range(3)) and T[2] == [0, 0, 0] and all(near(T[3][k], P[0][k]) for k in range(3)), "no routes: everything in left and right again", T)
check(max(max(map(abs, c)) for c in ch) < .9 and all(math.isfinite(v) for v in one[::7]), "nothing loud, nothing broken")

print("%d checks, %d failed" % (len(results), results.count(False)))
sys.exit(1 if False in results else 0)
