"""The Outboard in 421Thalamus (core/dev_outboard.h): a track goes out on outputs 3 and 4 of a null device, through a cable into the
input, and comes back in time with the same track that stayed inside. Any machine.

    python3 tools/native-lab/outboard_check.py build/alengine [outdir]
"""
import json, os, struct, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe = os.path.abspath(sys.argv[1]); base = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp())
SR, CH, results = 48000, 4, []
out = os.path.join(base, "outboard"); os.makedirs(out, exist_ok=True)


def check(ok, what, extra=None):
    results.append(bool(ok))
    print(("ok   " if ok else "FAIL ") + what + ("" if extra is None else "  " + json.dumps(extra)[:300]), flush=True)


def wav_write(path, v):
    data = struct.pack('<%df' % (2 * len(v)), *[x for x in v for _ in (0, 1)])
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32) + b'data' + struct.pack('<I', len(data)) + data)


# short clicks, unevenly spaced, so that a wrong place cannot fit
v = [0.0] * (SR * 30); at = 2000; k = 0
while at < len(v) - 100:
    for i in range(24): v[at + i] = .3 * (1 - i / 24)
    at += 9000 + (k * 7919) % 5000; k += 1
wav_write(os.path.join(out, "steps.wav"), v)
wav = os.path.join(out, "steps.wav")


def scene(delay, on=True, mix=100, ret="p1", send="p2", name="scene"):
    fx = [{"type": "outbd", "on": on, "id": "h1", "p": {"out": send, "in": ret, "delay": delay, "mix": mix, "_nbid": "h1"}}]
    node = lambda id, pan, fx: {"id": id, "kind": "audio", "vol": 1, "pan": pan, "fx": fx, "in": wav}
    s = {"sr": SR, "quantum": 128, "bpm": 120, "frames": SR * 30, "master": 1, "masterFx": [], "nodes": [node("a", -1, fx), node("b", 1, [])],
         "inputs": {"@master": [{"from": "a"}, {"from": "b"}]}}
    p = os.path.join(out, name + ".json"); json.dump(s, open(p, "w")); return p


for f in os.listdir(out):
    if f.startswith("rec.wav"): os.remove(os.path.join(out, f))
os.environ.update(AL_NULL_OUT_CH=str(CH), AL_NULL_CABLE="2", AL_NULL_EXTRA_DELAY="333")   # the hardware takes 333 samples of its own
sys.argv = [sys.argv[0], exe, exe, out]
src = open(os.path.join(HERE, "engine_project_test.py")).read()
g = {"__file__": os.path.join(HERE, "engine_project_test.py")}; exec(compile(src[:src.index("results = []")], "helpers", "exec"), g)
E = g["Engine"](); time.sleep(.2); marks = {}; t0 = time.time()


def mark(name, wait=1.6): time.sleep(wait); marks[name] = time.time() - t0


check(E.cmd(cmd="open", rate=SR, buffer=256).get("ok"), "the device opens"); t0 = time.time()
check(E.cmd(cmd="project", path=scene(0)).get("ok"), "the song loads")
r = E.cmd(cmd="outboard", id="h1"); check(r.get("ok") is False, "nothing is measured while the input is closed", r)
check(E.cmd(cmd="vxin", tracks="[]", open=True).get("ok"), "the input opens for it"); time.sleep(.4)
r = E.cmd(cmd="outboard", id="h1"); ms = r.get("ms", 0); check(r.get("ok") and r["found"] == 6, "the way out and back is measured", r)
r = E.cmd(cmd="outboard", id="nobody"); check(r.get("ok") is False and r.get("error") == "silent", "a device that is not there: nothing came back", r)
E.cmd(cmd="project", path=scene(ms)); check(E.cmd(cmd="play", beat=0).get("ok"), "it plays"); mark("in time", 2.2)
E.cmd(cmd="project", path=scene(ms, mix=50, name="half")); mark("half dry")
E.cmd(cmd="project", path=scene(0, ret="off", name="sendonly")); mark("send alone")
E.cmd(cmd="project", path=scene(ms, send="p1", name="own")); mark("onto the song's own outputs")
E.cmd(cmd="project", path=scene(ms)); E.cmd(cmd="vxin", tracks="[]"); mark("input closed")
E.cmd(cmd="stop"); time.sleep(.3); E.cmd(cmd="vxin", tracks="[]", open=True); time.sleep(.8)
E.cmd(cmd="play", beat=0); mark("again", 2.2)
E.cmd(cmd="stop"); time.sleep(.3)
st = E.cmd(cmd="status")
E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(5); check(E.p.returncode == 0, "and it quits")
one = g["wav_floats"](os.path.join(out, "rec.wav")); n = len(one) // 2; print("recorded", n / SR, "s")
L, R = one[0::2], one[1::2]


def offset(name):   # the last second before the mark: how much later the left (through the hardware) is than the right, and how loud
    e = int(marks[name] * SR) - 4000; a = max(0, e - SR)
    idx = [i for i in range(a, e) if R[i] > .29 and R[i - 1] < .2]
    best, bv = None, -1
    for d in range(-3000, 3001):
        s = sum(L[i + j + d] * R[i + j] for i in idx for j in range(0, 24, 4) if 0 <= i + j + d < n)
        if s > bv: best, bv = d, s
    q = sum(R[i + j] ** 2 for i in idx for j in range(0, 24, 4)) or 1
    return best, round(bv / q, 3), len(idx)


for name in ("in time", "again", "half dry"):
    o = offset(name); check(o[2] > 2 and abs(o[0]) <= 3 and .8 < o[1] < 1.05, name + ": the hardware's sound stands on the song", o)
for name in ("send alone", "onto the song's own outputs", "input closed"):
    o = offset(name); check(o[2] > 2 and o[0] == 0 and .98 < o[1] < 1.02, name + ": the track stays as it is", o)
print(sum(results), "of", len(results), "ok"); sys.exit(0 if all(results) else 1)
