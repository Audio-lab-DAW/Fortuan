#!/usr/bin/env python3
"""The Drum Bus becomes Strip in the catalog (30 Dec 2026; native/engine/core/dev_strip.h): Drums as it was, Vocal and Master with six
dials each, and presets for them. Run again after a merge (last of the scripts that touch 'dbus'); --check: only says."""
import json
import sys

from creative_time import PATH, choice, dial

STAGES = [dial('clean', 'Clean', 0, 100, 0, '%'), dial('ess', 'De-Ess', 0, 100, 0, '%'), dial('even', 'Even', 0, 100, 0, '%'), dial('body', 'Body', -100, 100, 0, '%'),
          dial('air', 'Air', 0, 100, 0, '%'), dial('room', 'Space', 0, 100, 0, '%'),
          dial('low', 'Low', 0, 100, 0, '%'), dial('tilt', 'Tilt', -100, 100, 0, '%'), dial('glue', 'Glue', 0, 100, 0, '%'), dial('warm', 'Warm', 0, 100, 0, '%'),
          dial('wide', 'Wide', 0, 100, 0, '%'), dial('loud', 'Loud', 0, 100, 0, '%')]
JOB = choice('job', 'Chain', [('drums', 'Drums'), ('vocal', 'Vocal'), ('master', 'Master')], 'drums')
REST = {'drive': 0, 'crunch': 0, 'damp': 20000, 'trans': 0, 'boom': 0, 'freq': 60, 'decay': 40, 'shape': 'soft', 'comp': False, 'out': 0, 'mix': 100}
PRESETS = [
    ('s-voc-pop', 'Vocal|Up front', 'vocal', dict(clean=50, ess=45, even=55, body=-10, air=40, room=18, out=2.5)),
    ('s-voc-warm', 'Vocal|Warm and close', 'vocal', dict(clean=35, ess=35, even=45, body=45, air=12, room=8, out=1.5)),
    ('s-voc-rap', 'Vocal|Rap, dry and steady', 'vocal', dict(clean=65, ess=40, even=85, body=15, air=30, room=0, out=3)),
    ('s-voc-soft', 'Vocal|Soft, in a room', 'vocal', dict(clean=25, ess=30, even=30, body=10, air=25, room=48, out=1)),
    ('s-voc-back', 'Vocal|Backing voices', 'vocal', dict(clean=80, ess=65, even=70, body=-55, air=30, room=38, out=3.5)),
    ('s-voc-talk', 'Vocal|Talking', 'vocal', dict(clean=80, ess=35, even=65, body=20, air=15, room=0, out=2.5)),
    ('s-mas-light', 'Master|A light touch', 'master', dict(low=20, tilt=0, glue=25, warm=15, wide=10, loud=15)),
    ('s-mas-club', 'Master|Club', 'master', dict(low=70, tilt=5, glue=45, warm=30, wide=25, loud=50)),
    ('s-mas-warm', 'Master|Warm and round', 'master', dict(low=35, tilt=-30, glue=40, warm=65, wide=10, loud=25)),
    ('s-mas-open', 'Master|Open and wide', 'master', dict(low=30, tilt=22, glue=15, warm=10, wide=60, loud=25)),
    ('s-mas-loud', 'Master|Loud', 'master', dict(low=45, tilt=5, glue=55, warm=40, wide=15, loud=80)),
]


def main():
    cat = json.loads(open(PATH, encoding='utf-8').read())
    d = next(q for q in cat['fx'] if q['type'] == 'dbus')
    was = json.dumps(d)
    d['name'], d['desc'] = 'Strip', 'A whole chain in one device: Drums (the Drum Bus), Vocal or Master, one dial for each step'
    ours = {q['k'] for q in STAGES}
    d['p'] = [q for q in d['p'] if q['k'] not in ours] + STAGES
    d['sel'] = [JOB] + [q for q in d['sel'] if q['k'] != 'job']
    zero = {q['k']: 0 for q in STAGES}
    d['presets'] = [p for p in d['presets'] if not p['id'].startswith('s-')]
    for p in d['presets']:
        p['v'] = {**p['v'], **zero, 'job': 'drums'}
    d['presets'] += [{'id': i, 'name': n, 'v': {**REST, **zero, **v, 'job': j}} for i, n, j, v in PRESETS]
    changed = json.dumps(d) != was
    print(('would change' if '--check' in sys.argv else 'changed') + ': Strip' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
