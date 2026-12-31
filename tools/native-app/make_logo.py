#!/usr/bin/env python3
"""The logo's one set of measures, written into every picture of it (Ilja, 30 and 31 Dec 2026: 'mathematically designed
correct'; picks ST3 WV1 CO2 SO1 WE1). Needs Google Chrome for the PNG files.

  python3 tools/native-app/make_logo.py [--check]      --check only says which SVG differs

Everything follows from the pill's height H = 390 (in a 1024 square):
- ONE line width for the wave and the end line: H / 12. Up to 64 px it is H / 9, so that it survives.
- The wave: half a wave, one wave, two waves, each third half as tall (4 : 2 : 1 twice over). It leaves 0.9 line widths of
  air to the pill's ends; its height is 96 / 440 of its length, as Ilja drew the line in December.
- The end line is always gold: light gold on dark, deep gold (#c48a1c) on light, so that it can be read there.
native/app/arrange/fortuan_logo.cpp draws the same measures live. Afterwards: make_icon.py, check_icon.py,
tools/store/make_assets.py and windows/make_art.py."""
import math, pathlib, re, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
L, R, T, H, MID = 131, 773, 317, 390, 512
AIR, TALL, GAP = .9, 96 / 440, 56


def num(v):
    return f'{v:.2f}'.rstrip('0').rstrip('.')


def wave(s, n=240):
    a, b = L + s * (AIR + .5), R - s * (AIR + .5)
    amp, ph, out = (b - a) * TALL, 0.0, []
    for i in range(n + 1):
        third = min(2, i * 3 // n)
        out.append(f'{a + (b - a) * i / n:.1f} {MID - amp * (1, .5, .25)[third] * math.sin(ph):.1f}')
        ph += 2 * math.pi * (.5, 1, 2)[third] * 3 / n
    return 'M' + 'L'.join(out)


PAIR = re.compile(r'<rect x="(8\d\d)(?:\.\d+)?" y="317(?:\.0)?" width="[\d.]+" height="390(?:\.0)?" rx="[\d.]+" fill="([^"]+)" ?/><path d="M[^"]*"([^>]*?) ?/>')


def redraw(svg, s):
    def one(m):
        x, line, rest = int(m[1]), m[2], m[3]
        line = (line if line == '#c48a1c' else '#ffd676') if line.startswith('#') else re.sub(r'#w(\d*)', r'#g\1', line)
        cut = (re.search(r'stroke="([^"]+)"', rest) or re.search(r'fill="([^"]+)"', rest))[1]
        return (f'<rect x="{x}" y="{T}" width="{num(s)}" height="{H}" rx="{num(s / 2)}" fill="{line}"/><path d="{wave(s)}" fill="none" '
                f'stroke="{cut}" stroke-width="{num(s)}" stroke-linecap="round" stroke-linejoin="round"/>')
    out, n = PAIR.subn(one, svg)
    assert n, 'no logo found'
    return out


BIG, SMALL = H / 12, H / 9
FILES = {'docs/brand/fortuan-logo.svg': BIG, 'docs/brand/fortuan-logo-light.svg': BIG, 'docs/brand/fortuan-logo-dots.svg': BIG, 'docs/brand/fortuan-app-icon.svg': BIG, 'docs/brand/fortuan-app-icon-small.svg': SMALL,
         'docs/brand/fortuan-wordmark.svg': BIG, 'docs/brand/fortuan-wordmark-navy.svg': BIG, 'feedback/public/logo.svg': BIG, 'feedback/public/mark.svg': BIG,
         'phone/public/mark.svg': BIG, 'install/icon.svg': SMALL}
PNGS = {'fortuan-app-icon.svg': ('fortuan-app-icon-master.png', 1), 'fortuan-app-icon-small.svg': ('fortuan-app-icon-small-master.png', 1), 'fortuan-logo.svg': ('fortuan-logo-master.png', 1), 'fortuan-logo-light.svg': ('fortuan-logo-light.png', 1),
        'fortuan-wordmark.svg': ('fortuan-wordmark.png', 2), 'fortuan-wordmark-navy.svg': ('fortuan-wordmark-navy.png', 2)}


def shot(svg, out, scale):
    w, h = re.search(r' width="(\d+)" height="(\d+)"', svg).groups()
    with tempfile.TemporaryDirectory() as t:
        page = pathlib.Path(t) / 'a.html'
        page.write_text(f'<!doctype html><meta charset=utf-8><style>*{{margin:0}}body{{overflow:hidden}}svg{{display:block}}</style>{svg}', encoding='utf-8')
        subprocess.run(['google-chrome', '--headless=new', '--no-sandbox', '--disable-gpu', '--hide-scrollbars', f'--window-size={w},{h}', f'--force-device-scale-factor={scale}',
                        '--default-background-color=00000000', f'--screenshot={out}', page.as_uri()], check=True, capture_output=True)


def main():
    bad = []
    for name, s in FILES.items():
        p = ROOT / name
        old = p.read_text(encoding='utf-8')
        new = redraw(old, s)
        if new != old:
            bad.append(name)
            if '--check' not in sys.argv:
                p.write_text(new, encoding='utf-8')
    if '--check' in sys.argv:
        print('the logo differs in: ' + ', '.join(bad) if bad else 'every logo has the same measures')
        return 1 if bad else 0
    for name, (png, scale) in PNGS.items():
        shot((ROOT / 'docs/brand' / name).read_text(encoding='utf-8'), ROOT / 'docs/brand' / png, scale)
    print('written:', ', '.join(bad) or 'nothing new', 'and', len(PNGS), 'PNG files')
    return 0


if __name__ == '__main__':
    sys.exit(main())
