#!/usr/bin/env python3
"""Writes the names Artist Name Lab comes with (native/app/res/names/names.txt).

    make_names.py NAMES.json [--ratings RATINGS.json]

NAMES.json: a list of {s: section, n: name, w: the idea, t: [topics], x: where an artist has it ("" = looked up, nobody)}.
RATINGS.json: a list of {i: id, r: amazing | great | okay | weak}: weak names stay out, the best stand first.
A name an artist already has stays out. One line per name: section, name, idea, topics, 1 = looked up and free.
"""
import argparse, json, pathlib, re, unicodedata

p = argparse.ArgumentParser()
p.add_argument("names")
p.add_argument("--ratings")
a = p.parse_args()
names = json.load(open(a.names, encoding="utf-8"))
marks = {}
if a.ratings:
    marks = {r["i"]: r["r"] for r in json.load(open(a.ratings, encoding="utf-8"))}
OUT = {"Swedish Jesus feat. Robot Jesus"}  # somebody's own


def ident(n):
    n = unicodedata.normalize("NFKD", n.lower())
    return re.sub(r"[^a-z0-9]+", "-", n).strip("-")[:80]


rank = {"amazing": 0, "great": 1, None: 2, "okay": 3}
rows = [x for x in names if not x.get("x") and x["n"] not in OUT and marks.get(ident(x["n"])) != "weak"]
rows.sort(key=lambda x: rank[marks.get(ident(x["n"]))])
clean = lambda s: re.sub(r"\s+", " ", s or "").strip()
first = lambda s: s[:1].upper() + s[1:]
lines = ["\t".join([x["s"], clean(x["n"]), first(clean(x.get("w"))), " ".join(x.get("t", [])), "1" if x.get("x") == "" else ""]) for x in rows]
to = pathlib.Path(__file__).resolve().parents[2] / "native/app/res/names/names.txt"
to.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(len(lines), "names in", to)
