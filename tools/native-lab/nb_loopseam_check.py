"""The loop goes round without a click, and an export starts on its beat whatever the Master holds (27 Dec 2026).

    python3 tools/native-lab/nb_loopseam_check.py build/alengine build/albus [outdir]

Any machine; the engine on its null device, its output recorded.
A loop whose length is no whole number of quanta (nearly every tempo), and a tone that fits into it exactly: whatever the tone
goes through, the loop must not be heard. Before, the engine cut the last quantum of a round short, so everything on its way
through a delaying effect, an echo or the delay compensation lost up to 127 frames each time: a click as loud as the tone.
Then the export: a Master effect that hands its sound on late must not push the song later in the file. And the metronome and
the count-in: they sound with the song, however late its effects make it leave the engine.
"""
import base64, json, os, subprocess, struct, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
Base = g["Engine"]
results = []
def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:400]), flush=True)

SR, BPM = 48000, 124.0
FPB = SR * 60 / BPM; A, B = round(4 * FPB), round(8 * FPB); LEN = B - A
F = 400 * SR / LEN                                    # 400 whole waves in the loop: about 207 Hz
def wav_write(path, x):
    d = np.stack([x, x], 1).astype("<f4").tobytes()
    open(path, "wb").write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32) + b"data" + struct.pack("<I", len(d)) + d)
def wav_read(path):
    d = open(path, "rb").read(); k = d.index(b"data") + 8; return np.frombuffer(d[k:k + (len(d) - k) // 8 * 8], "<f4").reshape(-1, 2).astype(float)
TONE = os.path.join(out, "tone.wav"); wav_write(TONE, 0.25 * np.sin(2 * np.pi * F * (np.arange(SR * 11) - A) / SR))
hit = np.zeros(SR); hit[:400] = 0.5 * np.hanning(400); HIT = os.path.join(out, "hit.wav"); wav_write(HIT, hit)

def track(i, f, at, dur, *fx): return {"id": i, "kind": "audio", "vol": 1, "pan": 0, "fx": [dict(x, id=i + str(k)) for k, x in enumerate(fx)], "aclips": [{"file": f, "at": at, "off": 0, "dur": dur, "gain": 1}] if f else []}
def scene(name, nodes, master=()):
    p = os.path.join(out, name + ".json")
    json.dump({"sr": SR, "bpm": BPM, "master": 1, "masterFx": list(master), "frames": SR * 11, "nodes": nodes, "inputs": {"@master": [{"from": n["id"]} for n in nodes]}}, open(p, "w")); return p
def engine(name):
    rec = os.path.join(out, name + ".rec.wav")
    for f in os.listdir(out):
        if f.startswith(name + ".rec"): os.remove(os.path.join(out, f))
    E = Base.__new__(Base); E.answers = []; E.cv = threading.Condition(); E.rec = rec
    E.p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1, env=dict(os.environ, AL_NULL_RECORD=rec))
    threading.Thread(target=E._read, daemon=True).start(); time.sleep(0.2); E.cmd(cmd="open", rate=SR, buffer=128); return E
def done(E): E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(10)

EQ = {"type": "eq", "p": {"lin": True}}               # 2048 frames late
ECHO = {"type": "delay", "p": {"time": 0.31, "feedback": 40, "mix": 50}}
def loop(name, nodes, two=True, freeze=False, live=None, late=None):   # late: these ends are given while it plays, as L does (smart loop)
    E = engine(name); r = E.cmd(cmd="project", path=scene(name, nodes)); frozen = 0
    E.cmd(cmd="twobuf", on=two, aheadMs=40, **({"live": json.dumps(live)} if live else {})); E.cmd(cmd="loop", on=not late, a=4, b=8)
    if freeze:   # played once, so its cost is known, then recorded
        E.cmd(cmd="play", beat=4); time.sleep(1.5); E.cmd(cmd="stop"); time.sleep(0.2); os.remove(E.rec) if os.path.exists(E.rec) else None
        for _ in range(80):
            f = E.cmd(cmd="freeze", dir=os.path.join(out, name + ".frz"), min=0); frozen = f.get("frozen", 0)
            if f.get("idle"): break
            time.sleep(0.1)
    E.cmd(cmd="play", beat=4, inMs=50)
    if late: time.sleep(0.5); E.cmd(cmd="loop", on=True, a=late[0], b=late[1])
    time.sleep(7.2); n = E.cmd(cmd="status").get("nonFinite", 0); E.cmd(cmd="stop"); time.sleep(0.1); done(E)
    x = wav_read(E.rec)[:, 0]
    if freeze: x = x[int(1.9 * SR):]   # behind the first run
    on = np.nonzero(np.abs(x) > 1e-4)[0]; s, e = on[0] + int(1.6 * SR), min(on[-1] - 3000, on[0] + int(7.1 * SR))   # behind the echo's rise, three seams
    t = np.arange(s, e); M = np.stack([np.sin(2 * np.pi * F * t / SR), np.cos(2 * np.pi * F * t / SR)], 1)
    c = np.linalg.lstsq(M[-15000:], x[s:e][-15000:], rcond=None)[0]; d = np.abs(x[s:e] - M @ c)
    return {"worst": round(float(d.max()), 5), "level": round(float(np.hypot(*c)), 3), "rounds": round((e - s) / LEN, 1), "frozen": frozen}

check(LEN % 128 not in (0, 1, 127), "the loop ends inside a quantum", LEN % 128)
tone = lambda *fx: [track("tone", TONE, 0, 10.9, *fx)]
RUNS = [("plain", tone(), {}, "a bare track"), ("late", tone(EQ), {}, "through a linear-phase EQ"), ("late1", tone(EQ), {"two": False}, "the same on one path"), ("live", tone(EQ), {"live": ["tone"]}, "the same as a live track"),
        ("wait", tone() + [track("other", HIT, 90, 1, EQ)], {}, "a bare track that waits for a late one"), ("echo", tone(ECHO), {}, "through an echo"), ("frozen", tone(EQ), {"freeze": True}, "the late track played from its recording"),
        ("smart", tone(), {"late": (3.98, 7.98)}, "switched on while it plays, ends a little before the beat")]
with ThreadPoolExecutor(4) as ex: R = list(ex.map(lambda r: loop(r[0], r[1], **r[2]), RUNS))
for (name, _, _, what), r in zip(RUNS, R):
    check(r["worst"] < 0.002 and r["level"] > 0.05 and (name != "frozen" or r["frozen"] == 1), "round the loop, no click: " + what, r)

def export(name, master, fx=()):
    E = engine(name); f = os.path.join(out, name + ".wav"); r = E.cmd(cmd="project", path=scene(name, [track("hit", HIT, 1, 1, *fx)], master)); b = E.cmd(timeout=60, cmd="bounce", out=f, to=4, tail=0.5); done(E)
    x = wav_read(f)[:, 0]; k = np.fft.rfft(x, 1 << 18) * np.conj(np.fft.rfft(hit, 1 << 18)); return int(np.argmax(np.fft.irfft(k)[:SR * 3])), b.get("latencyFrames")
want = round(FPB)
for name, master, fx in (("x0", (), ()), ("x1", ({"type": "limit", "p": {"look": 5}},), ()), ("x2", (EQ,), ()), ("x3", (EQ, {"type": "limit", "p": {"look": 3}}), (EQ,))):
    at, lead = export(name, master, fx)
    check(abs(at - want) <= 1, "exported, a hit on beat 1 is on beat 1; on the Master: " + (", ".join(m["type"] for m in master) or "nothing"), {"at": at, "want": want, "lead": lead})
def clicks(name, fx, master=()):   # a hit on beat 5 on the left, clicks on beats 4 and 6 and two before the song, all of them one spike
    E = engine(name); n = track("hit", HIT, 5, 1, *fx); E.cmd(cmd="project", path=scene(name, [n], master)); spike = base64.b64encode(struct.pack("<3f", 0.9, 0, 0)).decode()
    E.cmd(cmd="click", on=True, hi=spike, lo=spike, at="4:2,6:1", gain=1); E.cmd(cmd="cin", hi=spike, lo=spike, before="%.9f:2,%.9f:1" % (2 * FPB / SR, FPB / SR), gain=1)
    E.cmd(cmd="play", beat=4, inMs=1200); time.sleep(3.2); E.cmd(cmd="stop"); time.sleep(0.1); done(E)
    x = wav_read(E.rec)[:, 0]; at = np.nonzero(np.abs(np.diff(x, prepend=0)) > 0.4)[0]; at = at[np.diff(at, prepend=-9) > 1]
    y = x.copy(); y[at] = 0; k = np.fft.irfft(np.fft.rfft(y, 1 << 19) * np.conj(np.fft.rfft(hit, 1 << 19))); return [round((int(a) - int(np.argmax(k[:len(x)]))) / FPB, 3) for a in at]
CL = [("c0", ()), ("c1", (EQ,)), ("c2", (), (EQ,)), ("c3", (EQ,), ({"type": "limit", "p": {"look": 5}},))]
with ThreadPoolExecutor(4) as ex: R = list(ex.map(lambda c: clicks(*c), CL))
for c, r in zip(CL, R): check(r == [-3.0, -2.0, -1.0, 1.0], "count-in and metronome sound with the song: " + ["nothing late", "a late effect on the track", "on the Master", "on both"][int(c[0][1])], r)
print("%d of %d checks passed" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
