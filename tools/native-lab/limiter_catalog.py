#!/usr/bin/env python3
"""Puts the Limiter's mode Master (type mlim) into native/app/devices/catalog.json, before the old Limiter. Run again after a
conflict in catalog.json: take the other side's file, then this."""
import json
import os

CATALOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'app', 'devices', 'catalog.json')


def dial(k, label, lo, hi, start, unit, tip):
    return {'k': k, 'l': label, 's': [lo, hi, start, unit, 0], 'dial': True, 't': tip}


P = [
    dial('gain', 'Loudness', 0, 24, 0, 'dB', 'How hard the sound is pushed against the ceiling'),
    dial('ceil', 'Ceiling', -12, 0, -1, 'dB', 'No peak comes out above it'),
    dial('sty', 'Style', 0, 2, 1, 'sty', '0 is clean, 1 keeps hits punchy, 2 is loud. Between them it blends'),
    dial('smo', 'Smooth', 0, 100, 50, '%', 'How even the body is made'),
    dial('snp', 'Snap', 0, 100, 50, '%', 'How loud clicks and attacks pass'),
    dial('wrm', 'Warmth', 0, 100, 50, '%', 'Low overtones for the body, never for the snaps'),
    dial('bdy', 'Body', 0, 100, 50, '%', 'How far quiet parts of the body are lifted'),
    dial('rls', 'Release', -100, 100, 0, '', 'How soon it lets go: below 0 faster, above 0 slower'),
    dial('lnk', 'Link hits', 0, 100, 50, '%', 'How much left and right move together on hits'),
    dial('lnb', 'Link body', 0, 100, 100, '%', 'How much left and right move together on the rest'),
    dial('ease', 'Turn down', -24, 0, 0, 'dB', 'Pushes a part of the song less: automate it'),
]


def tick(k, label, on, tip):
    return {'chk': True, 'k': k, 'l': label, 'o': [], 'def': '1' if on else '0', 't': tip}


SEL = [
    {'chk': False, 'k': 'alg', 'l': 'Character', 'def': 'own', 't': 'Whose sound it has', 'o': [
        ['own', 'Neutral'], ['velvet', 'Velvet'], ['glass', 'Glass'], ['ember', 'Ember'], ['flint', 'Flint'],
        ['zita', 'Zita'], ['adclip', 'ADClip'], ['calf', 'Calf']]},
    tick('aus', 'Auto', True, 'Learn picks Style for your song. Moving Style turns it off'),
    tick('tp', 'True peak', True, 'Peaks between samples stay under the ceiling too'),
    tick('sub', 'Sub cut', False, 'Takes rumble under 25 Hz away'),
    tick('live', 'Quick', False, '2 ms delay for playing live. Off sounds best'),
    tick('lvl', 'Level', True, 'Slow stage: evens out loud parts'),
    tick('tips', 'Tips', True, 'Clips the tips of hits where the music hides it'),
    tick('pks', 'Peaks', True, 'Fast stage: catches what is left'),
]

BASE = {'an': 'post', 'auto': False, 'gs': 100, 'lin': False, 'gain': 0, 'ceil': -1, 'sty': 1, 'smo': 50, 'snp': 50, 'wrm': 50, 'bdy': 50, 'rls': 0,
        'lnk': 50, 'lnb': 100, 'ease': 0, 'alg': 'own', 'aus': True, 'tp': True, 'sub': False, 'live': False, 'lvl': True, 'tips': True, 'pks': True}


def preset(i, name, **v):
    return {'id': i, 'name': name, 'v': dict(sorted({**BASE, **v}.items()))}


PRESETS = [
    preset('start', 'Master|Clean start'),
    preset('stream', 'Master|Streaming, open', gain=3, sty=0),
    preset('club', 'Master|Club, punchy', gain=6, ceil=-.5),
    preset('fest', 'Master|Festival, loud', gain=8, ceil=-.3, sty=2),
    preset('film', 'Master|Film and tonal', gain=3, sty=0, rls=25),
    preset('peaks', 'Master|Just catch peaks', sty=0),
    preset('smooth', 'Smooth|Smooth but sharp', alg='velvet', gain=5, smo=55, snp=65, bdy=55),
    preset('pads', 'Smooth|Velvet pads', alg='velvet', gain=3, smo=75, snp=45, wrm=55, bdy=65),
    preset('warm', 'Smooth|Warm and full', alg='ember', gain=5, smo=55, snp=45, wrm=60, bdy=60),
    preset('thick', 'Smooth|Thick bass', alg='ember', gain=4, wrm=75, bdy=55, rls=20),
    preset('flac', 'Hi-fi|Open, for FLAC', alg='glass', gain=2, smo=40, bdy=45),
    preset('glassl', 'Hi-fi|Glass, a little louder', alg='glass', gain=5, snp=60, bdy=55),
    preset('stat', 'Hi-fi|Electrostatic speakers', alg='glass', gain=1, smo=30, snp=55, bdy=40),
    preset('dry', 'Hits|Dry drums', alg='flint', gain=5, snp=60, wrm=40, bdy=35),
    preset('click', 'Hits|Sharp clicks', alg='flint', gain=4, smo=40, snp=85, wrm=30, bdy=40),
    preset('kb', 'Hits|Kick and bass', gain=4, sty=1.4, sub=True),
    preset('psy', 'Psytrance|Psy master', gain=7, sty=1.5),
    preset('psyv', 'Psytrance|Psy, smooth and snappy', alg='velvet', gain=7, smo=60, snp=70),
    preset('zita', 'Other algorithms|Zita, light and quick', alg='zita', gain=4),
    preset('adc', 'Other algorithms|ADClip, hard', alg='adclip', gain=4),
    preset('calf', 'Other algorithms|Calf, slow and smooth', alg='calf', gain=4),
]

DEVICE = {'type': 'mlim', 'kind': 'fx', 'name': 'Limiter', 'group': 'Dynamics', 'color': '#ff9a3c', 'midi': False, 'viz': True,
          'desc': 'Makes a song or a track louder and keeps every peak under the ceiling', 'p': P, 'sel': SEL, 'presets': PRESETS, 'start': 'start',
          'sec': None, 'tabs': None}

S_BASE = {'an': 'post', 'auto': False, 'gs': 100, 'lin': False, 'gain': 0, 'ceil': -1, 'rls': 0, 'tp': True}


def small(i, name, **v):
    return {'id': i, 'name': name, 'v': dict(sorted({**S_BASE, **v}.items()))}


SIMPLE = {'type': 'slim', 'kind': 'fx', 'name': 'Simple Limiter', 'group': 'Dynamics', 'color': '#ff9a3c', 'midi': False, 'viz': True,
          'desc': 'Light limiter for tracks: louder, clean, never above the ceiling',
          'p': [P[0], P[1], dial('rls', 'Release', -100, 100, 0, '', 'How soon it lets go: below 0 faster, above 0 slower')],
          'sel': [tick('tp', 'True peak', True, 'Peaks between samples stay under the ceiling too')],
          'presets': [small('peaks', 'Tracks|Just catch peaks'), small('level', 'Tracks|A little louder', gain=3), small('bass', 'Tracks|Even bass', gain=5, rls=20),
                      small('drums', 'Tracks|Tight drums', gain=4, rls=-40), small('voice', 'Tracks|Voice, up front', gain=5, ceil=-2), small('pads', 'Tracks|Calm pads', gain=3, rls=60)],
          'start': 'peaks', 'sec': None, 'tabs': None}

if __name__ == '__main__':
    d = json.load(open(CATALOG, encoding='utf-8'))
    fx = [f for f in d['fx'] if f['type'] not in ('mlim', 'slim')]
    for f in fx:
        if f['type'] == 'limit':
            f['name'] = 'Classic Limiter'  # the one of older songs, a mode of the Simple Limiter
    at = next(i for i, f in enumerate(fx) if f['type'] == 'limit')
    fx[at:at] = [DEVICE, SIMPLE]
    d['fx'] = fx
    with open(CATALOG, 'w', encoding='utf-8') as f:
        f.write(json.dumps(d, ensure_ascii=False, separators=(',', ':')))
    print('Limiter, mode Master:', len(PRESETS), 'presets, Simple Limiter:', len(SIMPLE['presets']))
