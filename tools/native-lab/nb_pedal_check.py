"""The sustain pedal (CC 64) on an instrument that has none of its own. The engine on its null device, its output recorded.

    python3 tools/native-lab/nb_pedal_check.py build/alengine build/albus

Checks: a key let go with the pedal down sounds on and ends when it comes up; a key still held stays; Panic and Stop end what the
pedal holds; the live voices of an MPE keyboard do the same; a clip's own pedal lane holds its notes, and not past the clip.
"""
import json, os, subprocess, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = tempfile.mkdtemp(); sys.argv = [sys.argv[0], exe, albus, out]
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
Engine, wav_floats, REC = g["Engine"], g["wav_floats"], g["REC"]
bad = 0
def check(ok, what, extra=None):
    global bad; bad += not ok
    print(("ok   " if ok else "FAIL ") + what + ("" if ok or extra is None else "  " + json.dumps(extra)), flush=True)
r = subprocess.run([sys.executable, os.path.join(HERE, "song_check.py"), albus, out + "/song"], capture_output=True, text=True)
if r.returncode: raise SystemExit(r.stderr[-2000:])
scene = json.load(open(out + "/song/song.json")); scene["frames"] = 48000 * 30
pad = next(t for t in scene["tracks"] if t["id"] == "pad")
scene["tracks"] = [pad]; pad["fx"] = []; pad["sends"] = {}; pad["npmpe"] = 2
bpm = scene.get("bpm", 120); beat = 60 / bpm
def run(clips, act):
    pad["inst"]["clips" if "clips" in pad["inst"] else "clips"] = clips
    if "clips" in pad: pad["clips"] = clips
    sp = out + "/scene.json"; json.dump(scene, open(sp, "w"))
    if os.path.exists(REC): os.remove(REC)
    E = Engine(); time.sleep(.2); E.cmd(cmd="open", rate=48000, buffer=128); assert E.cmd(cmd="project", path=sp).get("ok")
    E.cmd(cmd="play", beat=0) if clips else (E.cmd(cmd="play", beat=0), time.sleep(.05), E.cmd(cmd="stop"), time.sleep(.3))
    held = act(E); E.cmd(cmd="quit"); time.sleep(.4)
    L = wav_floats(REC)[0::2]; W = 960
    return held, [max(map(abs, L[i:i + W])) for i in range(0, len(L) - W, W)]
def live(E, t, p=60, v=0.0): E.cmd(cmd="live", n="pad", t=t, p=p, v=v, req=1)
def mpe(E, t, c, p): E.cmd(cmd="mpe", n="pad", t=t, c=c, p=p, v=.9, req=1)
def loud(lev, a, b): return min(lev[int(a * 50):int(b * 50)] or [0])
def on_at(lev): return next(i for i, v in enumerate(lev) if v > 1e-3) / 50
Q = 1e-3
def plain(E):
    live(E, "on", 60, .9); time.sleep(.3); live(E, "cc", 64, 1); live(E, "off", 60); time.sleep(3); live(E, "cc", 64, 0); time.sleep(4)
_, lev = run([], plain); t = on_at(lev)
check(loud(lev, t + 2, t + 3) > Q, "a key let go with the pedal down sounds on", loud(lev, t + 2, t + 3))
check(max(lev[int((t + 6.3) * 50):int((t + 7) * 50)]) < Q, "it ends when the pedal comes up")
def both(E):
    live(E, "on", 60, .9); live(E, "cc", 64, 1); time.sleep(.3); live(E, "cc", 64, 0); time.sleep(2.5); live(E, "off", 60); time.sleep(4)
_, lev = run([], both); t = on_at(lev)
check(loud(lev, t + 1.5, t + 2.5) > Q, "a key still held stays when the pedal comes up")
check(lev[-3] < Q, "and ends with its own release")
def panic(E):
    live(E, "on", 60, .9); live(E, "cc", 64, 1); live(E, "off", 60); time.sleep(.5); live(E, "panic"); time.sleep(3.5)
    live(E, "on", 62, .9); time.sleep(.2); live(E, "off", 62); time.sleep(4)
_, lev = run([], panic)
check(lev[-3] < Q, "Panic ends it, and the pedal is up after that")
def fingers(E):
    mpe(E, "on", 1, 60); mpe(E, "on", 2, 64); mpe(E, "on", 3, 67); live(E, "cc", 64, 1)
    for c, p in ((1, 60), (2, 64), (3, 67)): mpe(E, "off", c, p)
    time.sleep(3); live(E, "cc", 64, 0); time.sleep(4); return E.cmd(cmd="status").get("live")
st, lev = run([], fingers); t = on_at(lev)
check(loud(lev, t + 2, t + 2.8) > Q and lev[-3] < Q, "three fingers on two live voices: the same", [loud(lev, t + 2, t + 2.8), lev[-3]])
def stop(E):
    live(E, "on", 60, .9); live(E, "cc", 64, 1); live(E, "off", 60); time.sleep(1); E.cmd(cmd="stop"); time.sleep(4)
_, lev = run([{"s": 60, "l": 4, "off": 0, "notes": [{"p": 60, "s": 0, "l": 1}]}], stop)
check(lev[-3] < Q, "Stop ends what only the pedal holds")
clip = {"s": 0, "l": 8, "off": 0, "notes": [{"p": 60, "s": 0, "l": .25, "v": .9}]}
def listen(E): time.sleep(8 * beat + 4)
_, dry = run([clip], listen); _, wet = run([{**clip, "cc": {"64": [{"b": 0, "v": 1}]}}], listen)
a = on_at(wet); end = 8 * beat
check(loud(wet, a + end - 1, a + end - .3) > Q, "a clip's pedal lane holds its note", loud(wet, a + end - 1, a + end - .3))
check(wet[-3] < Q, "not past the clip's end")
print(f"\n{bad} failed"); sys.exit(bool(bad))
