#!/usr/bin/env python3
"""Builds the two framework maps from map.json: map.html (the owner's, with plans and open work) and
about.html (the simple one: what is built, and what is coming marked Soon). Usage: python3 build.py [out folder]"""
import datetime, json, pathlib, subprocess, sys

here = pathlib.Path(__file__).resolve().parent
root = here.parents[1]
out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root / "build" / "framework-map")
data = json.loads((here / "map.json").read_text())

groups = data["columns"] + data["rows"]
ids = [n["id"] for g in groups for n in g["items"]]
gone = [p for g in groups for n in g["items"] for p in n.get("code", []) if not (root / p).exists()]
bad = [w for w in data["wires"] if w["from"] not in ids or w["to"] not in ids]
if gone or bad or len(ids) != len(set(ids)):
    sys.exit(f"map.json is out of date. Missing code paths: {gone}. Bad wires: {bad}. Ids must be unique.")

try:  # what is being built comes from the open pull requests, so it needs no hand upkeep
    prs = json.loads(subprocess.run(["gh", "api", "repos/{owner}/{repo}/pulls?per_page=100", "--jq", "[.[]|{title,isDraft:.draft}]"],
                                    cwd=root, capture_output=True, text=True, check=True).stdout)
except (OSError, subprocess.CalledProcessError):
    prs = []
    print("gh not available: the 'Being built' list is left out")

pages = {
    "map.html": (False, "How Fortuan works", "From your hands to your ears. Built, planned and being built.",
                 "A framework map of the Fortuan music program for its maker: inputs, screen, song, sound engine, outputs, what is planned and what is being built. Colour shows what kind of thing flows."),
    "about.html": (True, "How Fortuan works", "From your hands to your ears.",
                   "A simple one-screen framework map of the Fortuan music program: inputs, screen, song, the 421Thalamus sound engine and outputs, with colour showing what kind of thing flows."),
}
template = (here / "page.html").read_text()
out.mkdir(parents=True, exist_ok=True)
for name, (about, title, lead, search) in pages.items():
    d = dict(data, about=about, prs=[] if about else prs, date=datetime.date.today().isoformat())
    d.pop("_", None)
    if about:
        d.pop("next", None)
        d.pop("goals", None)   # and no goals or next steps in the About window
        for k in ("columns", "rows"):
            d[k] = [dict(g, items=[{f: v for f, v in n.items() if f not in ("now", "goal", "next", "step")} for n in g["items"]]) for g in d[k]]
    page = template.replace("__TITLE__", title).replace("__LEAD__", lead).replace("__SEARCH__", search)
    (out / name).write_text(page.replace("__DATA__", json.dumps(d).replace("</", "<\\/")))
    print(out / name)
