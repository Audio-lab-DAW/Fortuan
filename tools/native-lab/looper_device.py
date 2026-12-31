#!/usr/bin/env python3
"""The Looper in the catalog (30 Dec 2026; native/engine/core/dev_looper.h). Run again after a merge; --check: only says."""
import json
import sys

from creative_time import PATH, choice, device, dial

P = [dial('lev', 'Loop', -60, 12, 0, 'off'), dial('keep', 'Keep', 0, 100, 100, '%'), dial('dry', 'Through', 0, 100, 100, '%'), dial('early', 'Earlier', 0, 250, 0, 'ms'),
     dial('go', 'Record / Play', 0, 1, 0, 'x%'), dial('halt', 'Stop', 0, 1, 0, 'x%'), dial('undo', 'Undo', 0, 1, 0, 'x%'), dial('wipe', 'Clear', 0, 1, 0, 'x%')]
SEL = [choice('sync', 'Starts', [('now', 'At once'), ('beat', 'On beat'), ('bar', 'On bar')], 'bar'),
       choice('speed', 'Speed', [('half', 'Half'), ('one', 'Normal'), ('double', 'Double')], 'one'),
       {**choice('rev', 'Backwards', [], False), 'chk': True}]
PRESETS = [
    ('bar', 'Loop|In bars', {}),
    ('beat', 'Loop|In beats', {'sync': 'beat'}),
    ('free', 'Loop|Free, at once', {'sync': 'now'}),
    ('fade', 'Layers|Old layers fade', {'keep': 65}),
    ('cloud', 'Layers|Slow cloud', {'keep': 80, 'speed': 'half', 'lev': -3}),
    ('under', 'Layers|Quiet under you', {'lev': -9}),
    ('back', 'Tape|Backwards', {'rev': True}),
    ('up', 'Tape|Octave up', {'speed': 'double', 'lev': -4}),
    ('alone', 'Tape|Only the loop', {'dry': 0}),
]


def main():
    cat = json.loads(open(PATH, encoding='utf-8').read())
    new = device('loopr', 'Looper', '#5fd38d', 'Delay & space', 'Records what you play, repeats it, and records more on top', P, SEL, PRESETS, 'bar')
    at = next((i for i, q in enumerate(cat['fx']) if q['type'] == 'loopr'), None)
    changed = at is None or cat['fx'][at] != new
    if at is None:
        cat['fx'].insert(next(i for i, q in enumerate(cat['fx']) if q['type'] == 'tstop') + 1, new)
    else:
        cat['fx'][at] = new
    print(('would change' if '--check' in sys.argv else 'changed') + ': Looper' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
