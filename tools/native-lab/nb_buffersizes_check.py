"""Every buffer size that Settings > Audio offers (Ilja, 25 Dec 2026: from 32 up to 8192). Any machine; null device, about 30 s.

    python3 tools/native-lab/nb_buffersizes_check.py build/alengine build/albus [outdir]

With each size the card runs with it, nothing is late, and the output is the same as with 128, sample for sample, also through an edit
of the song while it plays (the sound goes on without a gap). With a big one the master's meter goes on moving between two buffers.
A card that takes less gets the most it takes, and the answer says so.
Also checks the short stopped render and the 128-frame fallback for automation and idle modulation.
"""
import json, math, os, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(HERE, "nb_played_check.py")).read()
g = {"__file__": os.path.join(HERE, "nb_played_check.py"), "__name__": "x"}
exec(compile(src[:src.index("\ndef off(")], "helpers", "exec"), g)
engine, scene, check, results, wav_floats, SR, out = (g[k] for k in ("engine", "scene", "check", "results", "wav_floats", "SR", "out"))

s = scene(bars=2)
s["nodes"][0]["delay"] = 0
s["nodes"] += [{"id": "p%d" % i, "kind": "midi", "vol": 0.3, "pan": 0, "fx": [], "inst": {"preset": "acid"},
                "clips": [{"s": 0, "l": 8, "off": 0, "notes": [{"s": b / 2, "l": 0.4, "p": 48 + i, "v": 0.8} for b in range(16)]}]} for i in range(3)]
s["inputs"]["@master"] += [{"from": "p%d" % i} for i in range(3)]
path = os.path.join(out, "sizes.json"); json.dump(s, open(path, "w"))
first = lambda x: next((i for i in range(0, len(x), 2) if x[i] or x[i + 1]), None)

def sound(E):
    n = os.path.basename(E.rec); f = max((f for f in os.listdir(out) if f.startswith(n)), key=lambda f: os.path.getsize(os.path.join(out, f)))   # the helper opened the card once before
    x = wav_floats(os.path.join(out, f)); return x[first(x):]

def size(n, sr=SR, ref=None):
    E = engine("size%d-%d" % (n, sr)); o = []
    a = E.cmd(cmd="open", rate=sr, buffer=n)
    E.cmd(cmd="project", path=path); E.cmd(cmd="twobuf", on=True, aheadMs=40); E.cmd(cmd="source", source="project")
    E.cmd(cmd="play", beat=0, inMs=100); time.sleep(1.5)
    st = E.cmd(cmd="status"); tb = st["twoBuf"]
    o.append((a["ok"] and E.cmd(cmd="running")["buffer"] == n and "buffer not set" not in a["notes"] and tb["state"] == "run" and tb["late"] == 0,
              "%d samples at %d Hz: the card runs with them, nothing is late" % (n, sr), [tb["late"], tb["queueQuanta"]]))
    E.cmd(cmd="project", path=path); time.sleep(1.2)
    st = E.cmd(cmd="status"); tb = st["twoBuf"]; E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(10)
    if sr != SR: o.append((tb["late"] == 0, "%d at %d Hz: nor after an edit" % (n, sr), tb["late"])); return o
    x = sound(E)
    if ref is None: return x
    m = min(len(x), len(ref), 2 * int(2.2 * SR)); bad = next((i for i in range(m) if x[i] != ref[i]), None)
    o.append((tb["late"] == 0 and m >= 2 * 2 * SR and bad is None, "%d: the same sound as with 128, sample for sample, through an edit while it plays" % n, [m // 2, None if bad is None else bad // 2, tb["late"]]))
    return o

def meters():
    p = subprocess.Popen([g["exe"]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1); lines = []
    def read():   # the helper's engine leaves these lines out
        for l in p.stdout:
            if l.startswith('{"ev":"meters"'): lines.append((time.time(), json.loads(l)["n"]))
    threading.Thread(target=read, daemon=True).start()
    def say(**o): p.stdin.write(json.dumps(o) + "\n"); p.stdin.flush()
    say(cmd="open", rate=SR, buffer=8192); say(cmd="project", path=path); say(cmd="source", source="project"); say(cmd="meters", on=True)
    say(cmd="play", beat=0, inMs=100); time.sleep(3); say(cmd="quit"); p.wait(10)
    t1 = lines[-1][0] if lines else 0; n = [k for t, k in lines if t1 - 2 < t < t1 - 0.2]
    most = max(n, default=0)
    return [(len(n) > 60 and sum(1 for k in n if k == 0) * 10 < len(n) and most < 4096, "8192 samples: the master's meter gets new sound at nearly every tick, not once in 170 ms", [len(n), n.count(0), most])]

def most():
    E = engine("most", AL_NULL_BLUETOOTH="1"); o = []
    a = E.cmd(cmd="open", rate=SR, buffer=8192); b = E.cmd(cmd="running")["buffer"]
    o.append((a["ok"] and b == 1024 and "takes 15 to 1024" in a["notes"], "a card that takes at most 1024 gets 1024, and it is said", [b, a["notes"]]))
    E.cmd(cmd="quit"); E.p.wait(10); return o

def short_render(buffer, mode, sample, disabled=False):
    name = f"short-{buffer}-{mode}-{disabled}"
    env = {"AL_SHORT_LIVE_OFF": "1"} if disabled else {}
    E = engine(name, **env)
    clip = {"s": 0, "l": 4, "off": 0, "notes": [{"s": 0, "l": 3, "p": 60, "v": 0.8}]}
    song = {"sr": SR, "bpm": 120, "frames": 2 * SR, "master": 1, "masterFx": [],
            "nodes": [{"id": "keys", "kind": "midi", "vol": 0.5, "pan": 0, "fx": [],
                       "inst": {"preset": "sampler", "sfile": sample, "ftype": "off"}, "clips": [clip]},
                      {"id": "audio", "kind": "audio", "vol": 1, "fx": []}],
            "inputs": {"@master": [{"from": "keys"}, {"from": "audio"}]}}
    assert E.cmd(cmd="open", rate=SR, buffer=buffer)["ok"]
    assert E.cmd(cmd="running")["buffer"] == buffer
    assert g["load"](E, name, song)["ok"]
    if mode == "modulation":
        handles = [{"h": 0, "n": "keys", "k": "vol", "map": [0, 1]}]
        graph = {"idle": 1, "lanes": [{"h": 0, "b": 0.5}],
                 "src": [{"t": 0, "id": "lfo", "node": "keys", "rt": 2, "hz": 1}],
                 "routes": [{"s": "lfo", "h": 0, "d": 0.4}]}
        assert E.cmd(cmd="pmap", gen=1, list=json.dumps(handles))["ok"]
        answer = E.cmd(cmd="pgraph", gen=1, g=json.dumps(graph))
        assert answer["ok"] and answer["idle"] and not answer.get("missing"), answer
    if mode == "automation":
        lanes = [{"n": "keys", "k": "vol", "map": [0, 1], "pts": [0, 0.5, 0, 1, 0.1, 0]}]
        answer = E.cmd(cmd="auto", list=json.dumps(lanes))
        assert answer["ok"] and answer["lanes"] == 1 and not answer.get("missing"), answer
        assert E.cmd(cmd="play", beat=0)["ok"]
    else:
        assert E.cmd(cmd="live", req=1, n="keys", t="on", p=60, v=0.8)["ok"]
    time.sleep(0.7)
    status = E.cmd(cmd="status")
    if mode != "automation":
        assert E.cmd(cmd="live", req=2, n="keys", t="off", p=60)["ok"]
    E.cmd(cmd="close"); E.cmd(cmd="quit"); E.p.wait(10)
    x = sound(E)
    length = SR // 2 * 2
    assert len(x) >= length and max(map(abs, x[:length])) > 0.01, (mode, len(x))
    return x[:length], status

def short_sizes():
    sample = os.path.join(out, "short-signal.wav")
    g["wav"](sample, [0.8 * math.sin(math.tau * 440 * i / SR) for i in range(SR)])
    auto_ref, _ = short_render(128, "automation", sample)
    # The 64-frame fade starts at the callback boundary, before the event's sample offset.
    after_fade = slice(64 * 2, None)
    for n in (32, 64):
        dry_ref, ref_status = short_render(n, "dry", sample, disabled=True)
        dry, st = short_render(n, "dry", sample)
        check(st["shortLiveQuanta"] > 0 and st["standing"]["nodesAvg"] == 1 and ref_status["shortLiveQuanta"] == 0,
              f"{n}: short blocks render the played instrument alone", st["standing"])
        check(dry[after_fade] == dry_ref[after_fade], f"{n}: the dry key's waveform matches the 128-frame render after the fade")
        auto, st = short_render(n, "automation", sample)
        check(auto == auto_ref and auto != dry_ref and st["autoQuanta"] > 0 and st["shortLiveQuanta"] == 0,
              f"{n}: automation plays at the same 128-frame cadence, sample for sample")
        mod_ref, _ = short_render(n, "modulation", sample, disabled=True)
        mod, st = short_render(n, "modulation", sample)
        # A live attack can land anywhere in the callback. Its offset relative to the LFO grid may
        # differ between runs even after aligning the audio, so allow one 128-frame LFO step.
        error = max(abs(a - b) for a, b in zip(mod[after_fade], mod_ref[after_fade]))
        moved = max(abs(a - b) for a, b in zip(mod[after_fade], dry_ref[after_fade]))
        check(st["shortLiveQuanta"] == 0 and st["pg"]["standQuanta"] > 0 and moved > 0.01 and error < 0.006,
              f"{n}: a Free LFO under a held key keeps the 128-frame cadence", [error, moved])

ref = size(128)
jobs = [lambda n=n: size(n, ref=ref) for n in (32, 64, 1024, 2048, 4096, 8192)] + [lambda: size(8192, 44100), lambda: size(32, 96000), meters, most]
with ThreadPoolExecutor(2) as ex:   # real time: few at once
    for f in [ex.submit(j) for j in jobs]:
        for a in f.result(): check(*a)
short_sizes()
print("%d/%d" % (sum(results), len(results))); sys.exit(0 if all(results) else 1)
