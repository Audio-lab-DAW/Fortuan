#!/usr/bin/env python3
"""The Drive's amplifiers in the catalog (30 Dec 2026; dev_amp.h, amp_voices.h): the choice of amp and cabinet, Low, Middle, High and the
microphone, and presets. Run again after a merge: it changes nothing that is already there. --check: says what it would change."""
import json
import sys

from creative_time import PATH, choice, dial

DIALS = [dial('low', 'Low', 0, 100, 50, '%'), dial('mid', 'Middle', 0, 100, 50, '%'), dial('high', 'High', 0, 100, 50, '%'), dial('mic', 'Mic', 0, 100, 45, '%')]
CHOICES = [
    {**choice('amp', 'Amp', [('off', 'Off'), ('clean', 'Clean'), ('blues', 'Blues'), ('rock', 'Rock'), ('lead', 'Lead'), ('bass', 'Bass')], 'off'),
     't': 'Plays the sound through a guitar or bass amp and its loudspeaker'},
    {**choice('cab', 'Speaker', [('own', "Amp's own"), ('one', 'One, open'), ('two', 'Two'), ('four', 'Four, closed'), ('eight', 'Eight, bass'), ('off', 'None')], 'own'),
     't': 'The loudspeaker the amp is heard through'}]
REST = {'low': 50, 'mid': 50, 'high': 50, 'mic': 45, 'amp': 'off', 'cab': 'own'}
BASE = {'an': 'post', 'auto': False, 'bias': 0, 'drive': 30, 'gs': 100, 'lin': False, 'mix': 100, 'tone': 20000, 'mode': 'rational', 'out': -7.4, **REST}
PRESETS = [
    ('amp-clean', 'Amps|Clean and warm', dict(amp='clean', drive=30)),
    ('amp-chime', 'Amps|Bright and clean', dict(amp='clean', drive=15, low=42, mid=42, high=62, mic=30)),
    ('amp-edge', 'Amps|Just breaking up', dict(amp='blues', drive=28)),
    ('amp-sing', 'Amps|Singing blues', dict(amp='blues', drive=68, mid=62, high=44)),
    ('amp-crunch', 'Amps|Dry crunch', dict(amp='rock', drive=22, low=45)),
    ('amp-rhythm', 'Amps|Rock rhythm', dict(amp='rock', drive=50, low=58, high=46)),
    ('amp-lead', 'Amps|Long lead', dict(amp='lead', drive=58, mid=66, high=40, mic=52)),
    ('amp-wall', 'Amps|Wall of guitars', dict(amp='lead', drive=72, low=66, mid=28, high=46, mic=52)),
    ('amp-bass', 'Bass amp|Round', dict(amp='bass', drive=24, high=36)),
    ('amp-growl', 'Bass amp|Growl', dict(amp='bass', drive=64, mid=64)),
    ('amp-under', 'Bass amp|Clean under, dirt over', dict(amp='bass', drive=85, low=30, mid=62, mix=45)),
    ('amp-acid', 'Amps|Acid line, rock amp', dict(amp='rock', drive=62, mid=60, high=42, mic=58)),
    ('amp-drums', 'Amps|Drums in small speaker', dict(amp='blues', cab='one', drive=45, mix=40)),
    ('amp-radio', 'Amps|Old radio', dict(amp='clean', cab='one', drive=40, low=8, mid=82, high=30, mic=85)),
]


def main():
    text = open(PATH, encoding='utf-8').read()
    cat = json.loads(text)
    d = next(q for q in cat['fx'] if q['type'] == 'drive')
    was = json.dumps(d)
    for key, more in (('p', DIALS), ('sel', CHOICES)):
        for q in more:
            i = next((i for i, o in enumerate(d[key]) if o['k'] == q['k']), len(d[key]))
            d[key][i:i + 1] = [q]
    d['desc'] = 'Warm saturation, or a guitar and bass amp with its speaker'
    for p in d['presets']:
        for k, v in REST.items():
            p['v'].setdefault(k, v)
    for i, name, v in PRESETS:
        assert not set(v) - set(BASE), i
        new = {'id': i, 'name': name, 'v': {**BASE, **v}}
        at = next((n for n, p in enumerate(d['presets']) if p['id'] == i), len(d['presets']))
        d['presets'][at:at + 1] = [new]
    changed = json.dumps(d) != was
    print(('would change' if '--check' in sys.argv else 'changed') + ': Drive' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
