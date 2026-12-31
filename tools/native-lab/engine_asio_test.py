"""The whole engine (alengine, Windows) playing through the pretend ASIO driver of native/tests/asio_fake.cpp.

    python tools/native-lab/engine_asio_test.py build/Release/alengine.exe build/Release/alasiocheck.exe

alasiocheck enters the driver in the registry (administrator) and takes it out again."""
import json, subprocess, sys, threading, time

exe, helper = sys.argv[1], sys.argv[2]
UID = "asio:{5A0F4210-0001-4A51-8000-0000000000A1}"
bad = 0


def check(ok, what, extra=None):
    global bad
    bad += not ok
    print(("ok   " if ok else "FAIL ") + what + ("" if ok or extra is None else "  " + json.dumps(extra)[:600]), flush=True)


subprocess.run([helper, "enter"], check=True)
p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
got, news = threading.Condition(), []


def read():
    for line in p.stdout:
        try: m = json.loads(line)
        except ValueError: continue
        with got:
            news.append(m); got.notify_all()


threading.Thread(target=read, daemon=True).start()


def cmd(c, **o):
    with got: news[:] = [m for m in news if m.get("re") != c]
    p.stdin.write(json.dumps(dict(o, cmd=c)) + "\n"); p.stdin.flush()
    end = time.time() + 20
    with got:
        while time.time() < end:
            for m in news:
                if m.get("re") == c: return m
            got.wait(0.5)
    return {"ok": False, "error": "no answer to " + c}


try:
    d = cmd("devices")
    mine = [x for x in d.get("devices", []) if x.get("uid") == UID]
    check(len(mine) == 1 and mine[0].get("transport") == "ASIO", "the engine lists the ASIO driver", d)
    a = cmd("open", uid=UID)
    check(a.get("ok"), "it opens", a)
    s = cmd("source", type="tone")
    check(s.get("ok"), "a tone plays", s)
    x = cmd("status"); time.sleep(1); y = cmd("status")
    check(y.get("callbacks", 0) - x.get("callbacks", 0) > 20, "the driver asks for sound", y)
    r = cmd("running")
    check(r.get("uid") == UID, "it is the device in use", r)
    w = cmd("asiopanel")
    check(w.get("ok"), "the driver's own window opens", w)
    c = cmd("close")
    check(c.get("ok"), "it closes", c)
    u = cmd("open", uid=UID, rate=48000, upsample=2)
    up = u.get("upsample", {})
    check(u.get("ok") and up.get("runs") == 2 and up.get("deviceRate") == 96000, "upsampled twice the driver runs at 96 kHz", u)
    x = cmd("status"); time.sleep(1); y = cmd("status")
    check(y.get("callbacks", 0) - x.get("callbacks", 0) > 20, "and asks for sound", y)
    c = cmd("close")
    check(c.get("ok"), "it closes again", c)
finally:
    try: p.stdin.close(); p.wait(10)
    except Exception: p.kill(); check(False, "the engine ends by itself")
    subprocess.run([helper, "clean"])
print("engine_asio:", bad, "failed")
sys.exit(1 if bad else 0)
