"""Fortuan's own engine on a real Mac: a played note's way out and back through a virtual cable (BlackHole), with the shorter
wait off and on. Nobody hears it. Run it from a program that may use the microphone, or nothing comes back.

    python3 tools/key-delay/engine_mac.py build/alengine
"""
import json, os, subprocess, sys, tempfile, threading, time

p = subprocess.Popen([os.path.abspath(sys.argv[1])], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
lines, cv = [], threading.Condition()
def read():
    for l in p.stdout:
        try: m = json.loads(l)
        except Exception: continue
        with cv: lines.append(m); cv.notify_all()
threading.Thread(target=read, daemon=True).start()
def wait(ok, secs):
    t = time.time() + secs
    with cv:
        while True:
            for m in lines:
                if ok(m): lines.remove(m); return m
            if time.time() > t: return {"ok": False, "error": "no answer"}
            cv.wait(.2)
def cmd(c, **o):
    p.stdin.write(json.dumps(dict(o, cmd=c)) + "\n"); p.stdin.flush(); return wait(lambda m: m.get("re") == c, 20)
try:
    d = next((x for x in cmd("devices")["devices"] if os.environ.get("AL_DEVICE", "BlackHole") in x["name"]), None)
    if not d: sys.exit("no BlackHole here")
    song = {"sr": 48000, "quantum": 128, "bpm": 120, "frames": 480000, "master": .8, "masterFx": [], "inputs": {"@master": [{"from": "pad"}]},
            "nodes": [{"id": "pad", "kind": "midi", "inst": {"preset": "pad"}, "clips": [], "vol": .25, "pan": 0, "fx": []}]}
    path = os.path.join(tempfile.mkdtemp(), "song.json"); json.dump(song, open(path, "w"))
    for buf in (128, 512):
        for low in (False, True):
            a = cmd("open", uid=d["uid"], rate=48000, buffer=buf); b = cmd("project", path=path)
            if not (a.get("ok") and b.get("ok")): print("open", a, b)
            cmd("played", ids='["pad"]', on=low)
            cmd("live", n="pad", t="on", p=60, v=.5, req=1); cmd("live", n="pad", t="off", p=60, req=2); time.sleep(1); use, t = [], time.time()
            while low and time.time() - t < 40 and (not use or use[-1][1] > .5):   # how long the card's wait takes to settle, in silence
                u = cmd("status").get("cycleUsage")
                if not use or use[-1][1] != u: use.append((round(time.time() - t, 1), u))
                time.sleep(.25)
            print("usage by second", use, flush=True)
            for _ in range(4):
                cmd("live", n="pad", t="on", p=60, v=.01, req=3); cmd("live", n="pad", t="off", p=60, req=4)
                s0 = cmd("status"); k = cmd("keydelay", n="pad", uid=d["uid"]); e = wait(lambda m: m.get("ev") == "keydelay" and ("ms" in m or "error" in m), 15); s = cmd("status")
                print(json.dumps({"asked": buf, "low": low, "buffer": s.get("buffer"), "usage": s.get("cycleUsage"), "ms": e.get("ms"), "lo": e.get("lo"), "hi": e.get("hi"), "cardMs": e.get("cardMs"), "found": e.get("found"), "error": e.get("error") or k.get("error"),
                                  "drops": s.get("overloads", 0) - s0.get("overloads", 0), "skips": s.get("clockSkips", 0) - s0.get("clockSkips", 0)}), flush=True)
                time.sleep(.3)
            cmd("played", ids="[]", on=True); cmd("close")
finally:
    try: cmd("close"); p.stdin.write('{"cmd":"quit"}\n'); p.stdin.flush(); p.wait(5)
    except Exception: p.kill()
