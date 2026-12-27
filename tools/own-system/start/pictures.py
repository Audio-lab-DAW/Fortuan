#!/usr/bin/env python3
"""The pictures of the start screen (Ilja's pick BT3): the wave draws itself inside the logo, the signs light up beside it.
  pictures.py <folder>     needs rsvg-convert and ImageMagick's convert"""
import math, os, subprocess, sys
to = sys.argv[1]; here = os.path.dirname(os.path.abspath(__file__)); os.makedirs(to, exist_ok=True)
FRAMES = 64
x, points = 232.0, [(232.0, 512.0)]
for w, a in ((146.7, -96), (73.3, 48), (73.3, -48), (36.7, 24), (36.7, -24), (36.7, 24), (36.7, -24)):
    points += [(x + w * k / 16, 512 + a * math.sin(math.pi * k / 16)) for k in range(1, 17)]; x += w
way = [0.0]
for p, q in zip(points, points[1:]): way.append(way[-1] + math.dist(p, q))
def wave(at):   # the first part of the line, at of its whole length
    end = at * way[-1]; line = [points[0]]
    for i in range(1, len(points)):
        if way[i] <= end: line.append(points[i]); continue
        k = (end - way[i - 1]) / (way[i] - way[i - 1]); p, q = points[i - 1], points[i]
        line.append((p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k)); break
    return 'M' + 'L'.join(f'{a:.1f} {b:.1f}' for a, b in line)
def svg(name, body, box='100 290 820 440', wide=492):
    text = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}"><defs><linearGradient id="w" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff"/><stop offset="1" stop-color="#cdd4fa"/></linearGradient><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffe391"/><stop offset="1" stop-color="#e6a730"/></linearGradient><radialGradient id="l"><stop offset="0" stop-color="#4a56c8" stop-opacity=".34"/><stop offset="1" stop-color="#4a56c8" stop-opacity="0"/></radialGradient></defs>{body}</svg>'
    subprocess.run(['rsvg-convert', '-w', str(wide), '-o', f'{to}/{name}.png'], input=text.encode(), check=True)
for i in range(FRAMES):
    line = f'<path d="{wave(i / (FRAMES - 1))}" fill="none" stroke="#070a1c" stroke-width="42" stroke-linecap="round" stroke-linejoin="round"/>' if i else ''
    svg(f'wave{i}', '<rect x="131" y="317" width="642" height="390" rx="195" fill="url(#w)"/>' + line + '<rect x="821" y="317" width="56" height="390" rx="28" fill="#fff" opacity=".13"/>')
svg('gold', '<rect x="821" y="317" width="56" height="390" rx="28" fill="url(#g)"/>')
svg('light', '<ellipse cx="500" cy="500" rx="500" ry="500" fill="url(#l)"/>', '0 0 1000 1000', 400)
for i in range(16):   # signs.png: two rows of eight
    subprocess.run(['convert', f'{here}/signs.png', '-crop', f'90x176+{i % 8 * 90}+{i // 8 * 176}', '+repage', f'{to}/sign{i}.png'], check=True)
