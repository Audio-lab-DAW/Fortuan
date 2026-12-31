#!/usr/bin/env python3
"""Sets hieroglyphs the way Egyptians did: in groups that fill a square, one group after the other. See docs/brand/hieroglyphs.md.
  set_signs.py --font <NotoSansEgyptianHieroglyphs-Regular.ttf> json  <out.json>    every sentence and every sign's outline
  set_signs.py --font ... splash <native/app/res/splash>                            the splash's two rows (signs.png, signs.txt)
  set_signs.py --font ... start  <tools/own-system/start/signs.png>                 two rows for Fortuan OS
Needs fonttools and pillow, and rsvg-convert or cairosvg."""
import argparse, io, json, os, re, shutil, subprocess
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

HERE = os.path.dirname(os.path.abspath(__file__))
GAP = .09          # between two signs of a group, in parts of the group's square
STROKE = .034      # every line gets at least this heavy, so that small signs are as strong as large ones
SPLASH = ('thunder', 'wake')        # above and below the logo in the app
START = ('wake', 'million')          # the same for Fortuan OS

class Font:
    def __init__(self, path):
        f = TTFont(path); self.f, self.cmap, self.set, self.signs = f, f.getBestCmap(), f.getGlyphSet(), {}
    def sign(self, ch):   # (width, height, outline) with its top left at 0, 0; 1000 units = the square
        if ch not in self.signs:
            name = self.cmap[ord(ch)]; g = self.f['glyf'][name]
            pen = SVGPathPen(self.set, lambda v: f'{v:.0f}')
            self.set[name].draw(TransformPen(pen, (1, 0, 0, -1, -g.xMin, g.yMax)))
            self.signs[ch] = (g.xMax - g.xMin, g.yMax - g.yMin, pen.getCommands())
        return self.signs[ch]

def parse(text):   # 'a*(b:c):d' -> nested ('v' or 'h', parts) or one sign
    pos = 0
    def part():
        nonlocal pos
        if text[pos] == '(':
            pos += 1; r = column(); assert text[pos] == ')', text; pos += 1; return r
        pos += 1; return text[pos - 1]
    def row():
        nonlocal pos
        r = [part()]
        while pos < len(text) and text[pos] == '*': pos += 1; r.append(part())
        return r[0] if len(r) == 1 else ('h', r)
    def column():
        nonlocal pos
        r = [row()]
        while pos < len(text) and text[pos] == ':': pos += 1; r.append(row())
        return r[0] if len(r) == 1 else ('v', r)
    r = column(); assert pos == len(text), text
    return r

def box(font, node, high, wide):
    """(w, h, [(sign, x, y, scale)]) of a part, as large as its room allows and never larger than the font draws it"""
    if isinstance(node, str):
        w, h, _ = font.sign(node); z = min(1, high * 1000 / h, wide * 1000 / w) / 1000
        return w * z, h * z, [(node, 0, 0, z)]
    kind, parts = node; n = len(parts)
    if kind == 'h':
        got = [box(font, p, high, wide) for p in parts]
        w = sum(g[0] for g in got) + GAP * (n - 1); h = max(g[1] for g in got)
        z = min(1, (wide - GAP * (n - 1)) / (w - GAP * (n - 1)))
        out, x = [], 0
        for gw, gh, s in got:
            out += [(c, x + a * z, (h - gh) * z / 2 + b * z, k * z) for c, a, b, k in s]; x += gw * z + GAP
        return x - GAP, h * z, out
    got = [box(font, p, high, wide) for p in parts]
    room = high - GAP * (n - 1); tall = sum(g[1] for g in got)
    if tall > room:   # flat signs keep their size as long as they can: the tall ones give way first
        lo, hi = 0, high
        for _ in range(40):
            m = (lo + hi) / 2
            if sum(min(m, g[1]) for g in got) > room: hi = m
            else: lo = m
        got = [box(font, p, min(lo, g[1]), wide) for p, g in zip(parts, got)]
    w = max(g[0] for g in got); out, y = [], 0
    for gw, gh, s in got:
        out += [(c, (w - gw) / 2 + a, y + b, k) for c, a, b, k in s]; y += gh + GAP
    return w, y - GAP, out

def sentences(font):
    r = {}
    for line in open(f'{HERE}/sentences.txt', encoding='utf-8'):
        if not line.strip() or line[0] == '#': continue
        code, says, sounds, place, signs = (p.strip() for p in line.split('|'))
        r[code] = dict(says=says, sounds=sounds, place=place, groups=[box(font, parse(g), 1, 1.12) for g in signs.split('-')])
    return r

def draw(font, groups, x, q, mirror=None):   # SVG of placed groups [(x, y, group)], each q high
    out = []
    for gx, gy, (w, h, signs) in groups:
        for c, a, b, z in signs:
            k = z * q; heavy = max(0, STROKE / z - 34)
            out.append(f'<path transform="translate({gx + a * q:.2f} {gy + ((1 - h) / 2 + b) * q:.2f}) scale({k:.5f})" d="{font.signs[c][2]}" stroke-width="{heavy:.0f}"/>')
    return ''.join(out)

def png(body, w, h, colour):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"><g fill="{colour}" stroke="{colour}" stroke-linejoin="round">{body}</g></svg>'.encode()
    if shutil.which('rsvg-convert'): return subprocess.run(['rsvg-convert'], input=svg, stdout=subprocess.PIPE, check=True).stdout
    import cairosvg
    return cairosvg.svg2png(bytestring=svg)

def row(groups, wide, q, gap):   # the groups spread over the width; [(x, group)]
    left = wide - sum(g[0] * q for g in groups)
    step = min(gap * 2.2, left / max(1, len(groups) - 1)); x = (wide - (sum(g[0] * q for g in groups) + step * (len(groups) - 1))) / 2
    r = []
    for g in groups: r.append((x, g)); x += g[0] * q + step
    return r

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--font', required=True); ap.add_argument('what', choices=('json', 'splash', 'start')); ap.add_argument('out')
    a = ap.parse_args(); font = Font(a.font); all_ = sentences(font)
    if a.what == 'json':
        json.dump(dict(signs={c: s for c, s in font.signs.items()}, sentences=all_), open(a.out, 'w'), ensure_ascii=False, separators=(',', ':'))
        return print(len(font.signs), 'signs', os.path.getsize(a.out), 'bytes')
    if a.what == 'splash':   # 1440 wide = twice the splash's 720 points: two rows, white; signs.txt: every group's box, in reading order
        W, Q, G = 1440, 104, 30
        groups, boxes = [], []
        for r, code in enumerate(SPLASH):
            for x, g in row(all_[code]['groups'], W - 120, Q, G):
                groups.append((x + 60, 8 + r * (Q + 16), g)); boxes.append((x + 60 - 6, r * (Q + 16) + 2, g[0] * Q + 12, Q + 12, r))
        from PIL import Image
        im = Image.open(io.BytesIO(png(draw(font, groups, 0, Q), W, 2 * (Q + 16), '#fff'))).getchannel('A')
        Image.merge('LA', (im.point(lambda v: 255), im)).save(f'{a.out}/signs.png', optimize=True)
        open(f'{a.out}/signs.txt', 'w').write(''.join('%d %d %d %d %d\n' % tuple(round(v) for v in b) for b in boxes))
        return print(len(boxes), 'groups', os.path.getsize(f'{a.out}/signs.png'), 'bytes')
    from PIL import Image   # Fortuan OS: 16 cells of 90 x 176, two rows of eight; a row's cells stand edge to edge
    body = []
    Q = 74
    for r, code in enumerate(START):
        placed = row(all_[code]['groups'], 712, Q, 16)
        body += [(x + 4, r * 176 + 88 - Q / 2, g) for x, g in placed]
    open(a.out, 'wb').write(png(draw(font, body, 0, Q), 720, 352, '#aab4f8'))

main()
