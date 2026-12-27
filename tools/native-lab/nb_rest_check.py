"""Energy saver, "Engine rests when stopped" (thalamus/parts/rest.inc), on the whole engine with a plug-in in the song.

    python3 tools/native-lab/nb_rest_check.py build/alengine <folder with mda-vst3.vst3> [outdir]

tests/rest_check.cpp compares the sound sample by sample; here: a standing song with a VST3 plug-in, Dual buffer on as in the
app. Without the command the plug-in is called all the time (task NB RL1); with it the engine sleeps, says so, and needs far less
of the processor; a key, Play and a new song wake it, and the plug-in then plays as before.
"""
import json, os, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
sys.argv = [sys.argv[0], sys.argv[1], sys.argv[2], out]
src = open(os.path.join(HERE, "nb_vst3_late_add_check.py")).read()
exec(compile(src[src.index("exe, folder"):src.index("def plug(st")], "helpers", "exec"))   # Engine, check, the scan, song(), vtrack(), load()

def cpu():   # seconds of processor time the engine has used, all threads
    try: f = open("/proc/%d/stat" % E.p.pid).read().rsplit(")", 1)[1].split()
    except OSError: return None
    return (int(f[11]) + int(f[12])) / os.sysconf("SC_CLK_TCK")
def share(s=5.0):
    a, t = cpu(), time.time(); time.sleep(s); b = cpu()
    return None if a is None or b is None else 100 * (b - a) / (time.time() - t)
def st(): return E.cmd(cmd="status")
def rests(): return st().get("rest", {}).get("now")
def blocks(): return next((x["blocks"] for x in st().get("plugins", []) if x.get("key") == "v1"), -1)
def until(f, s):
    t = time.time() + s
    while time.time() < t:
        if f(): return True
        time.sleep(0.05)
    return bool(f())

s = song([vtrack("v%d" % i, "mda JX10", "v%d" % i, clips=True, fx=[{"type": "reverb", "p": {}}]) for i in range(1, 9)])
opened = E.cmd(cmd="open", rate=48000, buffer=256).get("ok")
check(opened and load(E, s).get("ok"), "a song with eight plug-in tracks loads")
E.cmd(cmd="twobuf", on=True, aheadMs=40); E.cmd(cmd="meters", on=True)
time.sleep(1.5)
n = blocks(); time.sleep(0.5)
check(blocks() > n + 50 and not rests(), "standing, never asked to rest: the plug-ins are called all the time")
awake = share()
E.cmd(cmd="rest", on=True, after=1000)
check(until(rests, 5), "asked: it sleeps after its time of silence", st().get("rest"))
n = blocks(); asleep = share()
check(rests() and blocks() == n, "nothing calls the plug-ins now; status, asked meanwhile, does not wake it")
if awake is not None:
    print("     processor, engine standing: %.1f %% of a core awake, %.1f %% resting" % (awake, asleep))
    check(asleep < awake * 0.5, "it needs less than half of the processor", [awake, asleep])
E.cmd(cmd="reset")
E.cmd(cmd="live", n="v1", t="on", p=60, v=0.9, req=1); time.sleep(0.4); q = st()
check(not q["rest"]["now"] and q.get("peak", 0) > 0.01, "a key wakes it and the plug-in sounds", [q["rest"], q.get("peak")])
E.cmd(cmd="live", n="v1", t="off", p=60, req=2)
check(until(rests, 30), "and it sleeps again after the tail")
E.cmd(cmd="reset"); E.cmd(cmd="play", beat=0); time.sleep(1.5); q = st()
check(not q["rest"]["now"] and q.get("peak", 0) > 0.01, "Play wakes it", [q["rest"], q.get("peak")])
E.cmd(cmd="stop")
check(until(rests, 30), "Stop: it sleeps again")
check(load(E, s).get("ok") and not rests() and until(rests, 30), "a song that loads wakes it, then it sleeps")
E.cmd(cmd="rest", on=False); time.sleep(0.3); n = blocks(); time.sleep(0.5)
check(not rests() and blocks() > n + 50, "switched off: awake, the plug-ins are called again")
E.cmd(cmd="quit")
print("%d of %d" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
