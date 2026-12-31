#!/usr/bin/env python3
"""A CLAP plug-in computes on Fortuan's own threads (clap.thread-pool, host/clap_format.cpp).

    python3 tools/native-lab/clap_pool_check.py build/alengine <al-clap-test.clap> [outdir]

The test plug-in's gain asks for its block in 64 pieces and counts: every piece once, on a thread that may make sound, and never
from inside a piece or outside of a block. Then the same without the pool (the plug-in was refused): the same sound."""
import json, os, re, subprocess, sys, tempfile, time

exe, clap = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
out = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else tempfile.mkdtemp()); os.makedirs(out, exist_ok=True)
bad = 0
def check(ok, what, extra=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + what + ("" if ok else f"  {extra}"), flush=True)

def run(any_priority):
    said = out + "/pool.txt"
    if os.path.exists(said): os.remove(said)
    env = dict(os.environ, FORTUAN_TEST_POOL=said)
    env.pop("FORTUAN_POOL_ANY", None)
    if any_priority: env["FORTUAN_POOL_ANY"] = "1"   # a build machine gives no sound priority
    p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1, env=env)
    def cmd(**o):
        p.stdin.write(json.dumps(o) + "\n"); p.stdin.flush()
        for line in p.stdout:
            try: m = json.loads(line)
            except ValueError: continue
            if m.get("re") == o["cmd"]: return m
        return {}
    spec = lambda uid, key: {"path": clap, "uid": uid, "name": key, "key": key}
    song = {"sr": 48000, "quantum": 128, "bpm": 120, "master": 1, "frames": 48000 * 8, "masterFx": [], "inputs": {"@master": [{"from": "a"}]},
            "nodes": [{"id": "a", "kind": "inst", "vol": .3, "pan": 0, "inst": {"preset": "vst3", "vst3": spec("com.fortuan.test.tone", "tone")},
                       "clips": [{"s": 0, "l": 16, "off": 0, "notes": [{"s": 0, "l": 15, "p": 60, "v": .9}]}], "fx": [{"type": "vst3", "p": spec("com.fortuan.test.gain", "gain")}]}]}
    path = out + "/song.json"; json.dump(song, open(path, "w"))
    cmd(cmd="open", rate=48000, buffer=256)
    got = cmd(cmd="project", path=path)
    cmd(cmd="play", beat=0); time.sleep(3); st = cmd(cmd="status"); cmd(cmd="stop")
    p.stdin.write('{"cmd":"quit"}\n'); p.stdin.flush(); p.wait(20)
    text = open(said).read() if os.path.exists(said) else ""
    n = [int(x) for x in re.findall(r"\d+", text)] + [0, 0, 0]
    return got, st, n[:3], text

got, st, (yes, no, wrong), text = run(True)
check(sum(x.startswith("loaded") for x in got.get("plugins", [])) == 2, "the test tone and the test gain load", got)
check(yes > 100 and no == 0, "every block was computed on the pool", text)
check(wrong == 0, "every piece once, on a sound thread, never from inside a piece", text)
peak = st.get("peak", 0); check(peak > .01, "it sounds", st)
got, st, (yes, no, wrong), text = run(False)
check(wrong == 0 and yes + no > 100, "refused or not, nothing goes wrong", text)
check(abs(st.get("peak", 0) - peak) < 1e-4, "the same sound without the pool", [st.get("peak"), peak])
print(f"clap_pool_check: {bad} failed"); sys.exit(bad > 0)
