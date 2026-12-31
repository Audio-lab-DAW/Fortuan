"""An effect is switched, put in or taken out while the song plays, and nothing clicks (27 Dec 2026).

    python3 tools/native-lab/nb_switch_check.py build/alengine build/albus [outdir]

Any machine; the engine on its null device, its output recorded.
A low tone plays through a track (or the Master) while its effects change every half second. Whatever stands above 3 kHz then is
the click. Before, an effect came and went from one frame to the next: a step as high as what it did to the sound.
"""
import json, os, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
src = open(os.path.join(HERE, "nb_connect_check.py")).read()   # its scene and engine helpers
g = {"__file__": os.path.join(HERE, "nb_connect_check.py")}; sys.argv = [sys.argv[0], exe, albus, out]
exec(compile(src[:src.index("t = np.arange")], "helpers", "exec"), g)
engine, done, check, results, put, audio, path, wav_read, wav_write = (g[k] for k in ("engine", "done", "check", "results", "put", "audio", "path", "wav_read", "wav_write"))
SR = 48000
TONE = path("tone.wav"); wav_write(TONE, .3 * np.sin(2 * np.pi * 220 * np.arange(12 * SR) / SR))
HP = -np.sinc(2 * 3000 / SR * (np.arange(255) - 127)) * 2 * 3000 / SR * np.blackman(255); HP[127] += 1

def quieter(id): return {"type": "util", "id": id, "p": {"gain": -12}}
def verb(id): return {"type": "reverb", "id": id, "p": {"mix": 60, "decay": 3}}
def late(id): return {"type": "eq", "id": id, "p": {"lin": True, "bands": [{"on": True, "t": "bell", "f": 220, "g": -9, "q": 1}]}}
def off(d): return dict(d, on=False)
A, B, C = quieter("a"), verb("b"), late("c")
CASES = {"a level, switched on and off": [[A], [off(A)], [A], [off(A)], [A]], "a level, put in and taken out": [[], [A], [], [A], []], "a reverb": [[B], [], [B], [off(B)], [B]],
         "an effect that is late": [[], [C], [], [C], [off(C)]], "between two others": [[A, B, C], [A, C], [A, off(B), C], [off(A), B, C], [B]], "one for another": [[A], [B], [C], [A], [C]]}
def run(name, steps, master, quick, again=3):
    E = engine(name); scene = lambda i, fx: put(name + str(i), [dict(audio("t", TONE), aclips=[{"file": TONE, "at": 0, "off": 0, "dur": 11, "gain": 1}], fx=fx)], secs=20) if not master else at_master(name + str(i), fx)
    def at_master(n, fx):
        p = put(n, [dict(audio("t", TONE), aclips=[{"file": TONE, "at": 0, "off": 0, "dur": 11, "gain": 1}])], secs=20); d = json.load(open(p)); d["masterFx"] = fx; json.dump(d, open(p, "w")); return p
    E.cmd(cmd="edit", path=scene(0, steps[0])); E.cmd(cmd="twobuf", on=True, aheadMs=40); E.cmd(cmd="play", beat=0, inMs=50); time.sleep(.8)
    for i, s in enumerate(steps[1:], 1): E.cmd(cmd="edit", path=scene(i, s)); time.sleep(.03 if quick else .5)
    time.sleep(.5); st = E.cmd(cmd="status"); E.cmd(cmd="stop"); time.sleep(.1); done(E)
    tb = st.get("twoBuf", {})
    if tb.get("late", 0) + tb.get("rearmGaps", 0) and again: return run(name, steps, master, quick, again - 1)   # the machine was too busy for a block: that gap is not what is asked here
    x = wav_read(E.rec)[:, 0]; on = np.nonzero(np.abs(x) > 1e-3)[0]; y = np.convolve(x, HP, "same")[on[0] + 9600:on[-1] - 9600]
    gap = np.abs(x[on[0] + 9600:on[-1] - 9600]); gap = min(gap[i:i + 480].max() for i in range(0, len(gap) - 480, 240))
    return round(float(np.abs(y).max()), 5), round(float(gap), 3), st.get("protect", {}).get("nonFinite", 0)
JOBS = [(("s%d%d%d" % (k, m, q)), what, steps, m, q) for k, (what, steps) in enumerate(CASES.items()) for m, q in ((False, False), (True, False), (False, True)) if not (q and k in (2, 3))]
with ThreadPoolExecutor(6) as ex: R = list(ex.map(lambda j: run(j[0], j[2], j[3], j[4]), JOBS))
for (n, what, _, m, q), r in zip(JOBS, R): check(r[0] < .004 and r[1] > .02 and r[2] == 0, "no click, no gap: " + what + (", on the Master" if m else ", one edit straight after the other" if q else ""), {"above 3 kHz": r[0], "quietest 10 ms": r[1]})
print("%d of %d checks passed" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
