#!/usr/bin/env python3
"""Saturate's order of curves and tuned feedback in the catalog (30 Dec 2026; native/engine/core/dev_satroute.h), and presets.
Run again after a merge: it changes nothing that is already there. --check: says what it would change."""
import json
import sys

from creative_time import PATH, choice, dial

DIALS = [dial('fb', 'Feedback', 0, 100, 0, '%'), dial('fbn', 'Feedback note', 24, 84, 45, 'note')]
ROUTE = choice('route', 'Order', [('bands', 'Bands'), ('row', 'One after another'), ('side', 'Side by side'), ('ms', 'Middle and sides')], 'bands')
REST = {'fb': 0, 'fbn': 45, 'route': 'bands'}
BASE = {'bias': 0, 'd1': 20, 'd2': 20, 'd3': 20, 'l1': 0, 'l2': 0, 'l3': 0, 'm1': 'tube', 'm2': 'tube', 'm3': 'tube', 'mix': 100, 'out': 0, 'tone': 20000, 'x1': 150, 'x2': 2500, **REST}
# `out` was measured with fx_preset_loudness.cpp's program: about as loud as what goes in
PRESETS = [
    ('w-three-soft', 'Order|Three soft stages', dict(route='row', m1='tape', m2='tube', m3='soft', d1=8, d2=8, d3=6, tone=9000)),
    ('w-amp-stages', 'Order|Fuzz into tape', dict(route='row', m1='fuzz', m2='soft', m3='tape', d1=30, d2=12, d3=10, tone=5000)),
    ('w-parallel', 'Order|Clean, warm and torn', dict(route='side', m1='soft', m2='tube', m3='fold', d1=2, d2=25, d3=30, l3=-9, tone=9000)),
    ('w-wide-warm', 'Order|Clean middle, warm sides', dict(route='ms', m1='soft', m3='tube', d1=3, d3=35, tone=14000)),
    ('w-mono-dirt', 'Order|Dirty middle, clean sides', dict(route='ms', m1='tape', m3='soft', d1=40, d3=2, tone=9000)),
    ('w-ring-bass', 'Feedback|Bass that sings', dict(route='row', m1='tube', m2='tape', m3='soft', d1=15, d2=10, d3=5, fb=55, fbn=45, tone=6000, mix=70)),
    ('w-tuned-drums', 'Feedback|Drums on a note', dict(d1=15, d2=20, d3=10, m2='tape', fb=60, fbn=50, tone=7000, mix=60)),
    ('w-howl', 'Feedback|Near the howl', dict(route='side', m1='diode', m2='tube', m3='soft', d1=30, d2=25, d3=10, fb=88, fbn=57, tone=5000, mix=75)),
    ('w-air-sides', 'Feedback|Sides that ring', dict(route='ms', m1='soft', m3='sine', d1=2, d3=20, fb=45, fbn=64, tone=8000, mix=80)),
]
OUT = {'w-three-soft': -11.6, 'w-amp-stages': -13.4, 'w-parallel': -5.3, 'w-wide-warm': -10.6, 'w-mono-dirt': -10.1, 'w-ring-bass': -11.3, 'w-tuned-drums': -15.2, 'w-howl': -9.7, 'w-air-sides': -11.7}


def main():
    cat = json.loads(open(PATH, encoding='utf-8').read())
    d = next(q for q in cat['fx'] if q['type'] == 'sat')
    was = json.dumps(d)
    for q in DIALS:
        i = next((i for i, o in enumerate(d['p']) if o['k'] == q['k']), len(d['p']))
        d['p'][i:i + 1] = [q]
    i = next((i for i, o in enumerate(d['sel']) if o['k'] == 'route'), len(d['sel']))
    d['sel'][i:i + 1] = [ROUTE]
    d['desc'] = 'Three curves by band, in a row, side by side or on middle and sides, with a tuned feedback'
    for p in d['presets']:
        for k, v in REST.items():
            p['v'].setdefault(k, v)
    for i, name, v in PRESETS:
        new = {'id': i, 'name': name, 'v': {**BASE, **v, 'out': OUT.get(i, 0)}}
        at = next((n for n, p in enumerate(d['presets']) if p['id'] == i), len(d['presets']))
        d['presets'][at:at + 1] = [new]
    changed = json.dumps(d) != was
    print(('would change' if '--check' in sys.argv else 'changed') + ': Saturate' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
