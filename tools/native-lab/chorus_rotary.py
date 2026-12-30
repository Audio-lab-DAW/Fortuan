#!/usr/bin/env python3
"""The Chorus's rotary speaker in the catalog (30 Dec 2026; native/engine/core/dev_rotary.h): the mode, its Speed and Drive, and presets.
Run again after a merge: it changes nothing that is already there. --check: says what it would change."""
import json
import sys

from creative_time import PATH, dial

DIALS = [dial('spin', 'Speed', 0, 100, 0, '%'), dial('warm', 'Drive', 0, 100, 20, '%')]
MODE = ['rotary', 'Rotary']
REST = {'spin': 0, 'warm': 20}
BASE = {'an': 'post', 'auto': False, 'delay': 8, 'depth': 50, 'fb': 0, 'gs': 100, 'highcut': 20000, 'lin': False, 'lowcut': 20, 'mix': 100, 'mode': 'rotary', 'rate': 0.6,
        'shape': 'sine', 'sync': 'free', 'width': 80, **REST}
PRESETS = [
    ('rot-slow', 'Rotary|Slow organ', dict(spin=0, warm=15)),
    ('rot-fast', 'Rotary|Fast organ', dict(spin=100, warm=25)),
    ('rot-dirt', 'Rotary|Hot valve, fast', dict(spin=92, warm=78, width=70)),
    ('rot-guitar', 'Rotary|Guitar through it', dict(spin=45, warm=35, mix=70)),
    ('rot-pad', 'Rotary|Pad that breathes', dict(spin=12, warm=5, width=100, mix=80)),
    ('rot-one', 'Rotary|One microphone', dict(spin=78, warm=40, width=0)),
]


def main():
    cat = json.loads(open(PATH, encoding='utf-8').read())
    d = next(q for q in cat['fx'] if q['type'] == 'chorus')
    was = json.dumps(d)
    for q in DIALS:
        i = next((i for i, o in enumerate(d['p']) if o['k'] == q['k']), len(d['p']))
        d['p'][i:i + 1] = [q]
    opts = next(q for q in d['sel'] if q['k'] == 'mode')['o']
    if MODE not in opts:
        opts.append(MODE)
    d['desc'] = 'Chorus, ensemble, flanger, dimension and a rotary speaker'
    for p in d['presets']:
        for k, v in REST.items():
            p['v'].setdefault(k, v)
    for i, name, v in PRESETS:
        new = {'id': i, 'name': name, 'v': {**BASE, **v}}
        at = next((n for n, p in enumerate(d['presets']) if p['id'] == i), len(d['presets']))
        d['presets'][at:at + 1] = [new]
    changed = json.dumps(d) != was
    print(('would change' if '--check' in sys.argv else 'changed') + ': Chorus' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
