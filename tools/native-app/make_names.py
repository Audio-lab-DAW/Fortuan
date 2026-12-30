#!/usr/bin/env python3
"""Writes the names Artist Name Lab comes with (native/app/res/names: names.txt and name_fit.txt, songs.txt and song_fit.txt).

    make_names.py NAMES.json [--ratings RATINGS.json]
    make_names.py SONGNAMES.json --songs FIT.json

NAMES.json: a list of {s: section, n: name, w: the idea, t: [topics], x: where an artist has it ("" = looked up, nobody)}.
RATINGS.json: a list of {i: id, r: amazing | great | okay | weak}: weak names stay out, the best stand first.
A name an artist already has stays out. 
SONGNAMES.json: a list of {s: kind, n: name, w: the idea, m: [moods]}. FIT.json: {fit: {trait: weight}, out: [names that
never fitted]}, made from the picks on the rating page. One line per name: section, name, idea, topics, 1 = looked up and free.
"""
import argparse, json, pathlib, re, unicodedata

p = argparse.ArgumentParser()
p.add_argument("names")
p.add_argument("--ratings")
p.add_argument("--songs")
a = p.parse_args()
names = json.load(open(a.names, encoding="utf-8"))
marks = {}
if a.ratings:
    marks = {r["i"]: r["r"] for r in json.load(open(a.ratings, encoding="utf-8"))}
OUT = {"Swedish Jesus feat. Robot Jesus"}  # somebody's own


def ident(n):
    n = unicodedata.normalize("NFKD", n.lower())
    return re.sub(r"[^a-z0-9]+", "-", n).strip("-")[:80]


clean = lambda s: re.sub(r"\s+", " ", s or "").strip()
first = lambda s: s[:1].upper() + s[1:]
res = pathlib.Path(__file__).resolve().parents[2] / "native/app/res/names"
if a.songs:
    fit = json.load(open(a.songs, encoding="utf-8"))
    rows = [x for x in names if x["n"] not in fit.get("out", [])]
    (res / "songs.txt").write_text("".join("\t".join([x["s"], clean(x["n"]), first(clean(x.get("w"))), " ".join(x.get("m", []))]) + "\n" for x in rows), encoding="utf-8")
    (res / "song_fit.txt").write_text("".join(f"{k}\t{v:.3f}\n" for k, v in sorted(fit["fit"].items()) if abs(v) >= 0.02), encoding="utf-8")
    print(len(rows), "song names,", len(fit["fit"]), "weights")
    raise SystemExit
rank = {"amazing": 0, "great": 1, None: 2, "okay": 3}
rows = [x for x in names if not x.get("x") and x["n"] not in OUT and marks.get(ident(x["n"])) != "weak"]
rows.sort(key=lambda x: rank[marks.get(ident(x["n"]))])
lines = ["\t".join([x["s"], clean(x["n"]), first(clean(x.get("w"))), " ".join(x.get("t", [])), "1" if x.get("x") == "" else ""]) for x in rows]
# what the marks say about sections and lengths: where the taste of a new user starts
import math
seen, good = {}, {}
for x in names:
    m = marks.get(ident(x["n"]))
    if not m: continue
    k = len(re.findall(r"[\w']+", x["n"]))
    for t in ("s:" + x["s"], "w:" + (str(k) if k < 4 else "4" if k < 6 else "6")):
        seen[t] = seen.get(t, 0) + 1
        good[t] = good.get(t, 0) + (m in ("amazing", "great"))
n, g = sum(v for t, v in seen.items() if t[0] == "s"), sum(v for t, v in good.items() if t[0] == "s")
odds = lambda a, b: math.log((a + 1) / (b - a + 1))
(res / "name_fit.txt").write_text("".join(f"{t}\t{0.5 * (odds(good[t], seen[t]) - odds(g, n)) * seen[t] / (seen[t] + 6):.3f}\n" for t in sorted(seen)), encoding="utf-8")
to = res / "names.txt"
to.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(len(lines), "names in", to)
