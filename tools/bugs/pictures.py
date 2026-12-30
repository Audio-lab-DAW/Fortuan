#!/usr/bin/env python3
"""What changed between two sets of pictures of the app, without AI (docs/bugs/README.md).

    pictures.py GOOD NEW OUT [--again NEW2 [--moves FILE]]

GOOD = the last approved pictures, NEW = this build's, NEW2 = this build's once more: what differs between NEW and NEW2 moves
by itself (a clock, a random drawing) and is left out. FILE remembers those places from night to night. Pictures are compared pixel by pixel at full size, never resized.
The same change in many windows counts once. OUT gets changes.json and sheet-N.png: before, after and the difference side by
side, cut to the changed part at full sharpness. Exit code 0 = compared; the number of changes is in changes.json."""
import argparse
import hashlib
import json
import pathlib

import numpy as np
from PIL import Image, ImageDraw

BLOCK, MAX_CROP, PER_SHEET, SHEETS = 16, 700, 6, 4


def load(p):
    return np.asarray(Image.open(p).convert("RGB"))


def blocks(mask):
    h, w = mask.shape
    pad = np.pad(mask, ((0, -h % BLOCK), (0, -w % BLOCK)))
    return pad.reshape(pad.shape[0] // BLOCK, BLOCK, -1, BLOCK).any(axis=(1, 3))


def boxes(grid):
    """Touching or nearly touching blocks together: (x0, y0, x1, y1) in blocks."""
    left = {(int(y), int(x)) for y, x in zip(*np.nonzero(grid))}
    out = []
    while left:
        todo = [left.pop()]
        ys, xs = [], []
        while todo:
            y, x = todo.pop()
            ys.append(y)
            xs.append(x)
            for dy in range(-2, 3):
                for dx in range(-2, 3):
                    n = (y + dy, x + dx)
                    if n in left:
                        left.remove(n)
                        todo.append(n)
        out.append((min(xs), min(ys), max(xs) + 1, max(ys) + 1))
    return out


def moving(new, again, known):
    """Places that differ between two runs of the same build, added to the ones known before: {picture: [[y, x] of a block]}"""
    for p in sorted(new.rglob("*.png")):
        name, q = str(p.relative_to(new)), again / p.relative_to(new)
        if not q.exists() or p.read_bytes() == q.read_bytes():
            continue
        b, c = load(p), load(q)
        if b.shape == c.shape:
            had = {tuple(x) for x in known.get(name, [])}
            known[name] = sorted(had | {(int(y), int(x)) for y, x in zip(*np.nonzero(blocks((b != c).any(axis=2))))})
    return known


def compare(good, new, moves=None):
    olds = {str(p.relative_to(good)): p for p in sorted(good.rglob("*.png"))}
    news = {str(p.relative_to(new)): p for p in sorted(new.rglob("*.png"))}
    changes, same = {}, 0
    for name in sorted(olds.keys() & news.keys()):
        a, b = load(olds[name]), load(news[name])
        if a.shape != b.shape:
            changes[name] = {"in": [name], "size": [list(a.shape[1::-1]), list(b.shape[1::-1])], "px": a.shape[0] * a.shape[1]}
            continue
        mask = (a != b).any(axis=2)
        for y, x in (moves or {}).get(name, []):
            mask[y * BLOCK : (y + 1) * BLOCK, x * BLOCK : (x + 1) * BLOCK] = False
        if not mask.any():
            same += 1
            continue
        for x0, y0, x1, y1 in boxes(blocks(mask)):
            s = np.s_[y0 * BLOCK : y1 * BLOCK, x0 * BLOCK : x1 * BLOCK]
            # the changed pixels alone make the key: what lies around them may differ from window to window
            m = mask[s]
            ys, xs = np.nonzero(m)
            m = m[ys.min() : ys.max() + 1, xs.min() : xs.max() + 1]
            tight = np.s_[y0 * BLOCK + ys.min() : y0 * BLOCK + ys.max() + 1, x0 * BLOCK + xs.min() : x0 * BLOCK + xs.max() + 1]
            key = hashlib.sha1(np.packbits(m).tobytes() + a[tight][m].tobytes() + b[tight][m].tobytes()).hexdigest()
            ch = changes.setdefault(key, {"in": [], "at": [x0 * BLOCK, y0 * BLOCK, x1 * BLOCK, y1 * BLOCK], "px": int(m.sum())})
            if name not in ch["in"]:
                ch["in"].append(name)
    order = sorted(changes.values(), key=lambda c: (-c["px"], -len(c["in"])))
    return {"same": same, "changes": order, "gone": sorted(olds.keys() - news.keys()), "new": sorted(news.keys() - olds.keys())}


def row(good, new, n, c):
    name = c["in"][0]
    x0, y0, x1, y1 = c["at"]
    a, b = Image.open(good / name).convert("RGB"), Image.open(new / name).convert("RGB")
    x0, y0 = max(0, x0 - 24), max(0, y0 - 24)
    box = (x0, y0, min(a.width, x1 + 24, x0 + MAX_CROP), min(a.height, y1 + 24, y0 + MAX_CROP))
    a, b = a.crop(box), b.crop(box)
    d = np.abs(np.asarray(a, int) - np.asarray(b, int)).max(axis=2)
    lit = np.zeros((*d.shape, 3), np.uint8)
    lit[d > 0] = (255, 60, 160)
    out = Image.new("RGB", (a.width * 3 + 24, a.height + 26), (24, 24, 28))
    ImageDraw.Draw(out).text((4, 6), f"{n}: {name}" + (f" and {len(c['in']) - 1} more" if len(c["in"]) > 1 else "") + f", {c['px']} px   before | after | difference", fill=(230, 230, 230))
    for i, im in enumerate((a, b, Image.fromarray(lit))):
        out.paste(im, (i * (a.width + 12), 26))
    return out


def sheets(good, new, res, out):
    out.mkdir(parents=True, exist_ok=True)
    shown = [c for c in res["changes"] if "at" in c][: PER_SHEET * SHEETS]
    for k in range(0, len(shown), PER_SHEET):
        rows = [row(good, new, k + i + 1, c) for i, c in enumerate(shown[k : k + PER_SHEET])]
        im = Image.new("RGB", (max(r.width for r in rows), sum(r.height + 10 for r in rows)), (24, 24, 28))
        y = 0
        for r in rows:
            im.paste(r, (0, y))
            y += r.height + 10
        im.save(out / f"sheet-{k // PER_SHEET + 1}.png")
    (out / "changes.json").write_text(json.dumps(res, indent=1))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("good", type=pathlib.Path)
    ap.add_argument("new", type=pathlib.Path)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--again", type=pathlib.Path)
    ap.add_argument("--moves", type=pathlib.Path)
    o = ap.parse_args()
    known = json.loads(o.moves.read_text()) if o.moves and o.moves.exists() else {}
    if o.again:
        known = moving(o.new, o.again, known)
    if o.moves:
        o.moves.write_text(json.dumps(known))
    r = compare(o.good, o.new, known)
    sheets(o.good, o.new, r, o.out)
    print(f"{r['same']} pictures the same, {len(r['changes'])} different changes, {len(r['new'])} new, {len(r['gone'])} gone")
