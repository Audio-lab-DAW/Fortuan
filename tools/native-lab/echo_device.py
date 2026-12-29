#!/usr/bin/env python3
"""Puts the Echo (type ech, native/engine/core/dev_echo.h) into native/app/devices/catalog.json, before the Echo delay. Run again after a
conflict in catalog.json: take the other side's file, then this. The first five presets are the buttons under "Start with"."""
import json
import os

CATALOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'app', 'devices', 'catalog.json')


def dial(k, label, lo, hi, start, unit, log, tip):
    return {'k': k, 'l': label, 's': [lo, hi, start, unit, log], 'dial': True, 't': tip}


P = [
    dial('beat', 'Echo time', .05, 4, .75, 'beat', 1, 'From one echo to the next. It holds on to note lengths and follows the tempo'),
    dial('rep', 'Echo count', 0, 100, 50, 'echoes', 0, 'How many echoes are heard'),
    dial('lev', 'Echo volume', -30, 6, -7, 'dB', 0, 'How loud the first echo is'),
    dial('room', 'Duck echoes', 0, 100, 55, '%', 0, 'Echoes go down while the sound plays and come up in its gaps'),
    dial('str', 'Wobble', 0, 100, 45, '%', 0, 'How much the machine makes the echoes waver'),
    dial('drive', 'Distortion', 0, 100, 45, '%', 0, 'How hard the machine is driven: loud echoes get dirty'),
    dial('lowc', 'Cut lows', 20, 1000, 180, 'Hz', 1, 'Takes the lows out of the echoes'),
    dial('highc', 'Cut highs', 1000, 20000, 5200, 'Hz', 1, 'Takes the highs out of the echoes'),
    dial('dark', 'Darken repeats', 0, 100, 35, '%', 0, 'Every echo loses more highs than the one before'),
    dial('width', 'Stereo width', 0, 100, 55, '%', 0, 'How far the echoes go to the sides'),
    dial('swing', 'Swing', -100, 100, 0, '%', 0, 'Every second echo comes later or earlier'),
    dial('lean', 'Early/late', -100, 100, 0, '%', 0, 'All echoes come a little later or earlier'),
]

MACHINES = ['Clean', 'Reel', 'Worn', 'Bucket', 'Phone', 'Oil', 'Loop', 'Grit', 'Haze', 'Ensemble', 'Drum', 'Portable', 'Radio', 'Press', 'Burnt', 'Rack']
SEL = [
    {'chk': False, 'k': 'feed', 'l': 'Which notes', 'def': 'all', 't': 'Which notes echo', 'o': [['all', 'All'], ['ends', 'Ends'], ['own', 'Picked']]},
    {'chk': False, 'k': 'mach', 'l': 'Character', 'def': 'Reel', 't': 'The machine the echoes run through', 'o': [[m, m] for m in MACHINES]},
    {'chk': False, 'k': 'side', 'l': 'Sides', 'def': 'Bounce', 't': 'Where the echoes stand', 'o': [['Middle', 'Middle'], ['Bounce', 'Bounce'], ['Wide', 'Wide']]},
    {'chk': True, 'k': 'minds', 'l': 'Mind the chords', 'o': [], 'def': '1', 't': 'Echoes that do not fit the next chord step back when it comes'},
]
BASE = {'feed': 'all', 'mach': 'Reel', 'side': 'Bounce', 'minds': True, 'beat': .75, 'rep': 50, 'lev': -7, 'room': 55, 'str': 45, 'lowc': 180, 'highc': 5200,
        'dark': 35, 'width': 55, 'swing': 0, 'lean': 0}


def preset(i, name, **v):
    d = {**BASE, **v}
    d.setdefault('drive', d['str'])   # as it sounded when Strength set both
    return {'id': i, 'name': name, 'v': dict(sorted(d.items()))}


# Level: as Ilja heard and marked them in the sound picker (29 Dec 2026), 8 dB up from the first values.
PRESETS = [
    preset('slap', 'Start with|Slap', beat=.19, rep=12, lev=-2, room=0, lowc=250, highc=4200, dark=20, width=0, side='Middle'),
    preset('groove', 'Start with|Groove', lev=1),
    preset('throw', 'Start with|Throw', beat=.5, rep=68, lev=4, room=35, mach='Worn', lowc=260, highc=3600, dark=30, width=60, feed='ends'),
    preset('wide', 'Start with|Wide', beat=.25, rep=10, lev=-1, room=30, mach='Clean', lowc=300, highc=7000, dark=0, width=85, side='Wide'),
    preset('dub', 'Start with|Dub', rep=80, lev=3, room=45, mach='Oil', lowc=320, highc=2800, dark=45, width=45, feed='ends'),
    preset('trip', 'More|Triplet space', beat=2 / 3, rep=45, lev=0, room=60, mach='Bucket', lowc=220, highc=3200, dark=30, width=70),
    preset('phone', 'More|Old phone answer', beat=.5, rep=30, lev=3, room=20, mach='Phone', str=80, lowc=300, highc=3400, dark=0, width=80, feed='ends'),
    preset('gallop', 'More|Dark gallop', beat=.5, rep=60, lev=-1, room=65, mach='Worn', swing=60, lowc=260, highc=2600, dark=50, width=60),
]

DEVICE = {'type': 'ech', 'kind': 'fx', 'name': 'Echo', 'group': 'Delay & space', 'color': '#4cc9f0', 'midi': False, 'viz': True,
          'desc': 'An echo that knows the song: pick the notes that echo, see every echo, and it makes room by itself', 'p': P, 'sel': SEL, 'presets': PRESETS,
          'start': 'groove', 'sec': None, 'tabs': None}

if __name__ == '__main__':
    d = json.load(open(CATALOG, encoding='utf-8'))
    fx = [f for f in d['fx'] if f['type'] != 'ech']
    at = next(i for i, f in enumerate(fx) if f['type'] == 'delay')
    fx[at:at] = [DEVICE]
    d['fx'] = fx
    with open(CATALOG, 'w', encoding='utf-8') as f:
        f.write(json.dumps(d, ensure_ascii=False, separators=(',', ':')))
    print('Echo:', len(PRESETS), 'presets')
