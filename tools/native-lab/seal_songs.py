"""The songs of the Sound seal's check across computers (native/engine/alseal.cpp): every built-in device and instrument.

    python3 tools/native-lab/seal_songs.py outdir

Writes scenes and their sounds from native/app/devices/catalog.json and inst_presets.json. No random numbers and no maths
library in what is written, so the files are the same everywhere; they are made once and sent to each computer.
  effects-1 to -3   every effect on a track of its own: as it starts, its first preset, its last preset
  instruments-1, -2 every instrument on a track of its own: its first and its last preset
"""
import json, os, struct, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "native", "app", "devices")
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
cat = json.load(open(os.path.join(root, "catalog.json"))); ip = json.load(open(os.path.join(root, "inst_presets.json")))
SR, SECS = 48000, 6
def noise():
    x = 12345
    while True: x = (x * 1103515245 + 12345) & 0x7fffffff; yield (x >> 8) / 4194304 - 1
def source():
    """a saw chord, struck noise and a gap: something for every kind of effect"""
    nz = noise(); L, R = [], []; ph = [0.0] * 3; f = [110 / SR, 164.8 / SR, 277.2 / SR]
    for i in range(SR * SECS):
        b = i % (SR // 2); on = i < SR * 4 or i >= SR * 5; e = 1 - b / (SR // 2); v = 0
        for k in range(3): ph[k] = (ph[k] + f[k]) % 1; v += (2 * ph[k] - 1) * .16
        h = next(nz) * .5 * max(0, 1 - b / 4000) ** 2
        L.append((v * e + h) if on else 0); R.append((v * e * .7 - h * .5) if on else 0)
    return L, R
L, R = source(); d = struct.pack("<%df" % (2 * len(L)), *[x for p in zip(L, R) for x in p])
open(os.path.join(out, "src.wav"), "wb").write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32) + b"data" + struct.pack("<I", len(d)) + d)
notes = [{"p": p, "s": s, "l": l, "v": v} for p, s, l, v in [(36, 0, .5, .9), (38, 1, .25, .8), (42, 1.5, .2, .6), (48, 2, .9, .7), (52, 2, .9, .7), (55, 2, .9, .7), (60, 3, .4, .95), (40, 3.5, .4, .8), (45, 4, 2, .8), (64, 6, .5, 1), (57, 6.5, 1, .5)]]
def write(name, nodes): json.dump({"sr": SR, "frames": SR * SECS, "quantum": 128, "bpm": 120, "master": .5, "masterFx": [], "nodes": nodes, "inputs": {"@master": [{"from": n["id"]} for n in nodes]}}, open(os.path.join(out, name + ".json"), "w"))
SKIP = {"vst3", "outbd", "sdly"}
def start(f):
    p = {q["k"]: q["s"][2] for q in f.get("p", []) if isinstance(q.get("s"), list) and len(q["s"]) > 2}
    if isinstance(f.get("start"), dict): p.update(f["start"])
    return p
def preset(f, k):
    ps = [x for x in f.get("presets", []) if isinstance(x, dict)]
    if not ps: return start(f)
    q = ps[k]; return {**start(f), **(q["p"] if isinstance(q.get("p"), dict) else {a: b for a, b in q.items() if a not in ("name", "id", "g")})}
for n, how in enumerate([start, lambda f: preset(f, 0), lambda f: preset(f, -1)]):
    write("effects-%d" % (n + 1), [{"id": f["type"], "kind": "midi" if f.get("midi") else "audio", "vol": .5, "pan": 0, "aclips": [] if f.get("midi") else [{"file": "src.wav", "at": 0, "off": 0, "dur": SECS, "gain": 1}],
        **({"inst": {"preset": "saw", **ip["saw"]["new"]}, "clips": [{"s": 0, "l": 12, "off": 0, "notes": notes}]} if f.get("midi") else {}),
        "fx": [{"id": f["type"], "type": f["type"], "p": how(f)}]} for f in cat["fx"] if f["type"] not in SKIP])
for n, k in enumerate([0, -1]):
    write("instruments-%d" % (n + 1), [{"id": t, "kind": "midi", "vol": .5, "pan": 0, "fx": [], "inst": {**(v["list"][k]["p"] if v.get("list") else v.get("new", {})), "preset": t}, "clips": [{"s": 0, "l": 12, "off": 0, "notes": notes}]} for t, v in ip.items() if t not in ("vst3", "outbi")])
