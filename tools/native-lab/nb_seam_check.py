"""What an edit changes at once while the song plays goes on without a step (engine/mix/seam.h, 27 Dec 2026).

    python3 tools/native-lab/nb_seam_check.py build/alengine build/albus [outdir]

Any machine; the engine on its null device, its output recorded. A low tone plays while a device moves to another place, a clip is
moved, cut, taken away or put back under the playhead, a track or a group comes and goes, or the instrument is exchanged. The same with
the song stopped and a key held. Whatever
stands above 3 kHz then is the click. Before, each of these was a step as high as the sound stood.
"""
import os, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
exe, albus = sys.argv[1], sys.argv[2]
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
src = open(os.path.join(HERE, "nb_switch_check.py")).read()   # its scene and engine helpers
g = {"__file__": os.path.join(HERE, "nb_switch_check.py")}; sys.argv = [sys.argv[0], exe, albus, out]
exec(compile(src[:src.index("def off(d)")], "helpers", "exec"), g)
engine, done, check, results, put, audio, wav_read, TONE, HP = (g[k] for k in ("engine", "done", "check", "results", "put", "audio", "wav_read", "TONE", "HP"))

def clip(at=0, off=0, dur=11, **k): return dict({"file": TONE, "at": at, "off": off, "dur": dur, "gain": 1}, **k)
def tone(id, *clips, fx=(), **k): return dict(audio(id, TONE, *fx, **k), aclips=list(clips))
def keys(preset): return {"id": "k", "kind": "midi", "vol": .8, "pan": 0, "fx": [], "inst": {"preset": preset, "wave": "sine", "det": 0, "a": .06, "s": 1, "r": .1},
                          "clips": [{"s": 0, "l": 40, "off": 0, "notes": [{"s": i, "l": .9, "p": 57, "v": .8} for i in range(40)]}]}
def song(*nodes, inputs=None): return list(nodes), inputs
UP, LIMIT = {"type": "util", "p": {"gain": 9}}, {"type": "limit", "p": {"look": 0, "ceil": -14}}
ONE = tone("t", clip()); TWO = tone("u", clip(off=.0011), vol=.6)
GROUP = [ONE, TWO, {"id": "g", "kind": "group", "vol": 1, "pan": 0, "fx": []}], {"@master": [{"from": "t"}, {"from": "g"}], "g": [{"from": "u"}]}
SENT = [ONE, {"id": "r", "kind": "return", "vol": 1, "pan": 0, "fx": []}]
def sent(on): return SENT, {"@master": [{"from": "t"}, {"from": "r"}], "r": [{"from": "t", "send": .8}] if on else []}
CASES = {"a device moved to another place": [song(tone("t", clip(), fx=f)) for f in ((UP, LIMIT), (LIMIT, UP), (UP, LIMIT))],
         "a clip moved under the playhead": [song(tone("t", clip(off=o))) for o in (0, .0013, .0031, .0007)],
         "a clip taken away and put back": [song(ONE), song(tone("t")), song(ONE), song(tone("t", clip(gain=.3))), song(ONE)],
         "a track taken away and put back": [song(ONE, TWO), song(ONE), song(ONE, TWO), song(TWO), song(ONE, TWO)],
         "a group taken away and put back": [GROUP, song(ONE), GROUP],
         "a send switched on and off": [sent(0), sent(1), sent(0)],
         "an instrument exchanged": [song(keys(p)) for p in ("saw", "pad", "bass", "saw")]}
def run(k):
    steps = CASES[k]; n = "s%d" % list(CASES).index(k); worst = []
    for two in (False, True):   # one path, and the tracks rendered ahead
        E = engine(n + str(int(two))); E.cmd(cmd="edit", path=put(n + "0", *steps[0], secs=20)); E.cmd(cmd="twobuf", on=two, aheadMs=40); E.cmd(cmd="play", beat=0, inMs=50); time.sleep(.8)
        for i, s in enumerate(steps[1:], 1):
            r = E.cmd(cmd="edit", path=put(n + str(i), *s, secs=20)); time.sleep(.413 + .0017 * i)
            if not r.get("ok"): return "edit: " + str(r)
        E.cmd(cmd="stop"); time.sleep(.1); done(E)
        x = wav_read(E.rec)[:, 0]; on = np.nonzero(np.abs(x) > 1e-3)[0]; y = np.convolve(x, HP, "same")[on[0] + 9600:on[-1] - 4800]
        worst.append(round(float(np.abs(y).max()), 5)); peak = float(np.abs(x).max())
    return {"above 3 kHz": worst, "loudest": round(peak, 2)}
with ThreadPoolExecutor(3) as ex: R = list(ex.map(run, CASES))
for k, r in zip(CASES, R): check(isinstance(r, dict) and max(r["above 3 kHz"]) < .006 and r["loudest"] > .05, "no click: " + k, r)
# the same at many moments, wherever in the wave the edit lands, and every third one straight after the one before it (28 Dec 2026)
def often(k, again=3):
    steps = CASES[k]; n = "o%d" % list(CASES).index(k); worst = []
    for two in (False, True):
        seq = [put("%s%d_%d" % (n, two, i), *(steps[0] if i == 0 else steps[1 + (i - 1) % (len(steps) - 1)]), secs=30) for i in range(33)]
        E = engine(n + str(int(two))); E.cmd(cmd="edit", path=seq[0]); E.cmd(cmd="twobuf", on=two, aheadMs=40); E.cmd(cmd="play", beat=0, inMs=50); time.sleep(.8)
        for i, q in enumerate(seq[1:]):
            r = E.cmd(cmd="edit", path=q); time.sleep(.004 if i % 3 == 0 else .13 + .0017 * (i * 7 % 11))
            if not r.get("ok"): return "edit: " + str(r)
        tb = E.cmd(cmd="status").get("twoBuf", {}); E.cmd(cmd="stop"); time.sleep(.1); done(E)
        x = wav_read(E.rec)[:, 0]; on = np.nonzero(np.abs(x) > 1e-3)[0]; y = np.convolve(x, HP, "same")[on[0] + 9600:on[-1] - 4800]; worst.append(round(float(np.abs(y).max()), 5))
        if tb.get("late", 0) + tb.get("rearmGaps", 0) and again: return often(k, again - 1)   # the machine was too busy for a block: that gap is not what is asked here
    return {"above 3 kHz": worst}
OFTEN = [k for k in CASES if "clip taken" in k or "send" in k or "track" in k or "group" in k]
with ThreadPoolExecutor(3) as ex: R = list(ex.map(often, OFTEN))
for k, r in zip(OFTEN, R): check(isinstance(r, dict) and max(r["above 3 kHz"]) < .004, "no click at any of 32 moments: " + k, r)
LOW = {"type": "filter", "p": {"freq": 900, "q": .7}}
def stopped(k):   # the song stands still, a held key sounds
    E = engine("held%d" % k); K = dict(keys("pad"), clips=[], vol=.2)
    way = [dict(K, fx=[dict(x, id=x["type"]) for x in f]) for f in ((UP, LOW), (LOW,), (), (UP, LOW))] if k == 0 else [K, K, K]
    master = [(), (UP,), ()]
    E.cmd(cmd="edit", path=put("h%d_0" % k, [way[0]], None, secs=20)); E.cmd(cmd="live", n="k", t="on", p=57, v=.8, req=1); time.sleep(.8)
    for i, w in enumerate(way[1:], 1):
        r = E.cmd(cmd="edit", path=put("h%d_%d" % (k, i), [w], None, secs=20, **({"master": master[i]} if k else {}))); time.sleep(.413)
        if not r.get("ok"): return "edit: " + str(r)
    E.cmd(cmd="live", n="k", t="off", p=57, req=2); time.sleep(.3); done(E)
    x = wav_read(E.rec)[:, 0]; on = np.nonzero(np.abs(x) > 1e-3)[0]; y = np.convolve(x, HP, "same")[on[0] + 9600:on[-1] - 9600]
    return {"above 3 kHz": round(float(np.abs(y).max()), 5), "loudest": round(float(np.abs(x).max()), 2)}
with ThreadPoolExecutor(3) as ex: R = list(ex.map(stopped, (0, 1)))
for k, r in zip(("devices taken away and put back", "a device on the Master comes and goes"), R): check(isinstance(r, dict) and r["above 3 kHz"] < .006 and r["loudest"] > .05, "no click while the song is stopped and a key is held: " + k, r)
print("%d of %d checks passed" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
