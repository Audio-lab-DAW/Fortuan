"""What a plug-in is told about the song's place: the time signature, the bar it is in and the loop.

    python3 tools/native-lab/nb_plugtime_check.py build/alengine <folder with al-strict-synth.vst3 and al-clap-test.clap> [outdir]

Two bars of 4/4, then 3/4, then 7/8 from beat 14; the loop 8 to 17.5 crosses the last change. The two test plug-ins write down what
they hear (FORTUAN_TEST_TIME). Needs an engine built with the plug-in kit (-DVST3_SDK_ROOT=..., -DAL_SDK_EXAMPLES=ON).
"""
import json, os, re, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
exe, folder = sys.argv[1], os.path.abspath(sys.argv[2])
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
told = os.path.join(out, "told.txt"); os.environ["FORTUAN_TEST_TIME"] = told
src = open(os.path.join(HERE, "nb_vst3_late_add_check.py")).read()
g = {}; exec(compile(src[src.index("import subprocess"):src.index("E = Engine()")], "helpers", "exec"), dict(globals()), g)
exec("import subprocess, threading"); globals().update(g); Engine.__init__.__globals__.update(globals())

E = Engine(); time.sleep(.2)
found = {p["name"]: dict(p, path=b["path"]) for b in E.cmd(cmd="plugins", folders=folder, timeout=120).get("bundles", []) if b.get("ok") for p in b["plugins"]}
if not all(n in found for n in ("AL Strict Synth", "Fortuan Test Gain")): check(False, "the test plug-ins are found", sorted(found)); sys.exit(1)
check(E.cmd(cmd="open", rate=48000, buffer=128).get("ok"), "the device opens")
spec = lambda n, k: {"path": found[n]["path"], "uid": found[n]["uid"], "name": n, "key": k}
def song(loop, sigs=None):
    s = {"sr": 48000, "quantum": 128, "bpm": 240, "master": 1, "masterFx": [], "inputs": {"@master": [{"from": "a"}]},
         "nodes": [{"id": "a", "kind": "midi", "vol": .5, "pan": 0, "inst": {"preset": "vst3", "vst3": spec("AL Strict Synth", "k1")},
                    "fx": [{"type": "vst3", "id": "d", "p": spec("Fortuan Test Gain", "k2")}],
                    "clips": [{"s": 0, "l": 24, "off": 0, "notes": [{"s": b, "l": .4, "p": 60, "v": .8} for b in range(24)]}]}]}
    if sigs: s["sigs"] = sigs
    p = os.path.join(out, "song.json"); json.dump(s, open(p, "w")); return E.cmd(cmd="project", path=p)
def play(secs, **loop):
    open(told, "w").close(); E.cmd(cmd="loop", **(loop or {"on": 0})); E.cmd(cmd="play", beat=0); time.sleep(secs); E.cmd(cmd="stop"); time.sleep(.2)
    R = {"vst3": [], "clap": []}
    for l in open(told):
        m = re.match(r"(\w+) (\d+)/(\d+) (?:bar (-?\d+) )?at (\S+) loop (\S+) (\S+) song (\S+)", l)
        R[m[1]].append({"sig": (int(m[2]), int(m[3])), "no": m[4] and int(m[4]), "at": float(m[5]), "loop": (float(m[6]), float(m[7])), "song": float(m[8])})
    return R
def right(rows, bars, loop):   # every line one of the bars, and heard while the song is in it
    seen = set()
    for r in rows:
        k = next((i for i, b in enumerate(bars) if abs(b[0] - r["at"]) < 1e-3), None)
        if k is None or bars[k][1] != r["sig"] or r["no"] not in (None, k) or r["loop"] != loop: return False
        if not r["at"] - 1e-3 <= r["song"] < r["at"] + bars[k][1][0] * 4 / bars[k][1][1] + 1e-3: return False
        seen.add(k)
    return seen
BARS = [(0, (4, 4)), (4, (4, 4)), (8, (3, 4)), (11, (3, 4)), (14, (7, 8)), (17.5, (7, 8)), (21, (7, 8))]
check(song(None, [[0, 4, 4], [8, 3, 4], [14, 7, 8]]).get("ok"), "the song loads")
R = play(5.0)
for k in R: check(right(R[k], BARS, (0, 0)) >= {0, 1, 2, 3, 4} if R[k] and right(R[k], BARS, (0, 0)) else False, k + ": the time signature and the bar, through both changes", R[k][:8])
R = play(7.0, on=1, a=8, b=17.5)
for k in R:
    s = right(R[k], BARS, (8, 17.5)); again = sum(1 for r in R[k] if r["at"] == 8)
    check(bool(s) and s <= {0, 1, 2, 3, 4} and again >= 2, k + ": the loop, and the bar goes back with it", R[k][:12])
check(song(None).get("ok"), "a song that says nothing"); R = play(2.0)
for k in R: check(bool(R[k]) and right(R[k], [(4 * i, (4, 4)) for i in range(9)], (0, 0)) is not False, k + ": 4/4", R[k][:4])
E.cmd(cmd="quit")
print("%d of %d checks passed" % (sum(results), len(results))); sys.exit(0 if all(results) else 1)
