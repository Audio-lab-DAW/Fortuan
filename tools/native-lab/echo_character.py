#!/usr/bin/env python3
"""The dials of 27 Dec 2026 for the echoes, put into native/app/devices/catalog.json:

  etape           nine more machines and three more kinds of warmth; the colour: Low, Mid and High of every echo, what each trip
                  round the loop adds to them, and where the three bands sit; whether Lean moves each echo further or all alike
  delay, tdelay   Swing and Lean (native/engine/core/echo_groove.h)

At their defaults the new dials do nothing, and every preset gets them there, so all presets sound as before. Presets of its own
are added only when Ilja has marked them good (GOOD).

  python3 tools/native-lab/echo_character.py            adds what catalog.json lacks
  python3 tools/native-lab/echo_character.py --check    says what it would change, writes nothing

catalog.json is one line, so two branches that change it always conflict: take the other side's file, then run this again."""
import json, os, sys

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'app', 'devices', 'catalog.json')


def dial(k, label, lo, hi, default, unit, log=0):
    return {'dial': True, 'k': k, 'l': label, 's': [lo, hi, default, unit, log]}


GROOVE = [dial('swing', 'Swing', -100, 100, 0, '%'), dial('lean', 'Lean', -100, 100, 0, '%')]
DIALS = {
    'delay': GROOVE,
    'tdelay': GROOVE,
    'etape': [dial('cl', 'Low', -12, 12, 0, 'dB'), dial('cm', 'Mid', -12, 12, 0, 'dB'), dial('ch', 'High', -12, 12, 0, 'dB'),
              dial('el', 'Low per trip', -6, 6, 0, 'dB'), dial('em', 'Mid per trip', -6, 6, 0, 'dB'), dial('eh', 'High per trip', -6, 6, 0, 'dB'),
              dial('cfl', 'Low from', 60, 800, 200, 'Hz', 1), dial('cfm', 'Mid at', 200, 6000, 1000, 'Hz', 1), dial('cfh', 'High from', 1500, 14000, 4000, 'Hz', 1)],
}
OPTIONS = {('etape', 'mach'): ['Oil', 'Ensemble', 'Drum', 'Portable', 'Phone', 'Radio', 'Press', 'Burnt', 'Rack'], ('etape', 'wtype'): ['Press', 'Burn', 'Bits']}
CHOICES = {'etape': [{'chk': False, 'k': 'leanw', 'l': 'Lean moves', 'o': [['each', 'Each further'], ['row', 'All alike']]}]}   # the first is what songs before it have
DESC = {'etape': 'Tape and analogue echo: sixteen machines, five ways of working, one of them with eight heads on one loop.'}
GOOD = {}   # type: [(id, name, what differs from a new device)]


def main():
    check = '--check' in sys.argv
    text = open(PATH, encoding='utf-8').read()
    cat = json.loads(text)
    assert json.dumps(cat, separators=(',', ':'), ensure_ascii=False) == text, 'catalog.json is not in its plain one-line form'
    for d in cat['fx']:
        t = d['type']
        d['desc'] = DESC.get(t, d['desc'])
        for q in DIALS.get(t, []):
            if not any(x['k'] == q['k'] for x in d['p']):
                d['p'].append(q)
            for p in d['presets']:
                p['v'].setdefault(q['k'], q['s'][2])
        for q in CHOICES.get(t, []):
            if not any(x['k'] == q['k'] for x in d['sel']):
                d['sel'].append(q)
            for p in d['presets']:
                p['v'].setdefault(q['k'], q['o'][0][0])
        for s in d['sel']:
            for o in OPTIONS.get((t, s['k']), []):
                if [o, o] not in s['o']:
                    s['o'].append([o, o])
        have = {p['id'] for p in d['presets']}
        for i, name, v in GOOD.get(t, []):
            if i not in have:
                d['presets'].append({'id': i, 'name': name, 'v': {**{q['k']: q['s'][2] for q in d['p']}, **{q['k']: q['o'][0][0] for q in CHOICES.get(t, [])}, **v}})
    out = json.dumps(cat, separators=(',', ':'), ensure_ascii=False)
    print('nothing to change' if out == text else 'would change it' if check else 'changed')
    if out != text and not check:
        open(PATH, 'w', encoding='utf-8').write(out)


if __name__ == '__main__':
    main()
