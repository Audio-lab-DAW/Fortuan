"""What an export and an automation lane keep to (31 Dec 2026).

    python3 tools/native-lab/nb_exportrange_check.py build/alengine build/albus [outdir]

The tail of an exported range is what rings after it, never the clip or the note that comes next in the song. A lane on a fader
moves with the sound it belongs to, however late the track's effects hand that sound on. A clip's filter lane that jumps stays
as loud as the clip.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(HERE, "nb_loopseam_check.py")).read()
exec(compile(src[:src.index("def loop(name")], "helpers", "exec"))
E = engine("exp")
def export(name, nodes, a, b, tail=0, auto=()):
    f = os.path.join(out, name + ".wav")
    r = E.cmd(timeout=60, cmd="bounce", scene=scene(name, nodes), out=f, rate=SR, auto=json.dumps(list(auto)), **{"from": a, "to": b}, tail=tail)
    if not r.get("ok"): check(False, name, r); return np.zeros((SR, 2))
    return wav_read(f)
rms = lambda x: float(np.sqrt(np.mean(x ** 2))) if len(x) else 0.0
sec = 60 / BPM; at = lambda x, a, b: x[int(a * SR):int(b * SR)]

# the range 0..4 with two seconds of tail; the song goes on at beat 4 and one clip lies across the end
long = {"id": "l", "kind": "audio", "vol": 1, "pan": 0, "fx": [], "aclips": [{"file": TONE, "at": 0, "off": 0, "dur": 10, "gain": 1}]}
two = track("t", TONE, 4, 3)
end = 4 * sec
x = export("range", [long, two], 0, 4, 2)
check(rms(at(x, .2, end)) > .1 and rms(at(x, end + .01, end + 2)) < 1e-5, "the tail holds no sound from beyond the range", rms(at(x, end + .01, end + 2)))
k = int(end * SR); check(np.abs(np.diff(x[k - 200:k + 400, 0])).max() < .02, "and the clip that lies across its end stops without a click", float(np.abs(np.diff(x[k - 200:k + 400, 0])).max()))
x = export("ring", [track("e", TONE, 0, 1.9, ECHO)], 0, 4, 2)
check(rms(at(x, end + .1, end + .5)) > .005, "an echo still rings out", rms(at(x, end + .1, end + .5)))
midi = lambda *n: {"id": "m", "kind": "midi", "inst": {"preset": "psyb"}, "fx": [], "vol": 1, "pan": 0, "clips": [{"s": 0, "l": 16, "off": 0, "notes": list(n)}]}
here, there = {"p": 45, "s": 0, "l": 1, "v": .8}, {"p": 45, "s": 4.5, "l": 2, "v": .8}
a, b = export("one", [midi(here)], 0, 4, 2), export("both", [midi(here, there)], 0, 4, 2)
check(rms(a) > .001 and np.abs(a - b).max() < 1e-6, "nor a note from beyond it", float(np.abs(a - b).max()))

# the fader falls at beat 2, behind an effect that is 2048 frames late
fall = [{"n": "t", "k": "vol", "pts": [0, 1, 0, 2, 1, 0, 2.001, 0, 0], "map": [0, 1]}]
def last(name, *fx):
    x = np.abs(export(name, [track("t", TONE, 0, 4, *fx)], 0, 4, 0, fall)[:, 0]); return int(np.nonzero(x > .02)[0].max())
p, q = last("dry", ), last("late", EQ)
check(abs(p - 2 * FPB) < 1500 and abs(p - q) < 700, "a lane moves with its sound behind a late effect", {"without": p, "with": q})
E.cmd(cmd="close"); E.cmd(cmd="quit")

# a closed low-pass filter that jumps open and shut, with resonance
f = os.path.join(out, "fenv.json"); pts = []
for i in range(40): pts += [[i * .1, float(i % 2), 0], [i * .1 + .099, float(i % 2), 0]]
n = {"id": "a", "kind": "audio", "vol": 1, "pan": 0, "fx": [], "aclips": [{"file": TONE, "at": 0, "off": 0, "dur": 1.9, "gain": 1, "env": {"cut": pts, "res": [[0, 1, 0], [4, 1, 0]]}}]}
json.dump({"sr": SR, "bpm": BPM, "master": 1, "masterFx": [], "frames": SR * 2, "nodes": [n], "inputs": {"@master": [{"from": "a"}]}}, open(f, "w"))
r = subprocess.run([albus, f, f[:-4] + "wav"], capture_output=True, text=True)
top = float(np.abs(wav_read(f[:-4] + "wav")).max()) if r.returncode == 0 else -1
check(0 < top < 2.5, "a filter lane that jumps makes no spike", top if r.returncode == 0 else r.stderr[-200:])
print("%d checks, %d failed" % (len(results), results.count(False))); sys.exit(results.count(False) > 0)
