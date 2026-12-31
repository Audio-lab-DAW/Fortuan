#!/usr/bin/env python3
"""Outboard in the catalog, the effect and the instrument (30 Dec 2026; native/engine/core/dev_outboard.h, native/instruments/outbi.cpp). Run again after a merge; --check: only says."""
import json
import os
import re
import sys

from creative_time import PATH, choice, device, dial

P = [dial('send', 'Send', -60, 12, 0, 'off'), dial('ret', 'Return', -60, 24, 0, 'off'), dial('delay', 'Delay', 0, 500, 0, 'ms'), dial('mix', 'Mix', 0, 100, 100, '%')]
OUT = [('off', 'None')] + [('p%d' % k, '%d + %d' % (2 * k - 1, 2 * k)) for k in range(1, 17)]
IN = [('off', 'None')] + [('p%d' % k, '%d + %d' % (2 * k - 1, 2 * k)) for k in range(1, 5)] + [('m%d' % k, str(k)) for k in range(1, 9)]
SEL = [choice('out', 'Output', OUT, 'off'), choice('in', 'Input', IN, 'off')]
PRESETS = [
    ('start', 'Hardware|Not connected yet', {}),
    ('insert', 'Hardware|Insert on 3 + 4', {'out': 'p2', 'in': 'p2'}),
    ('blend', 'Hardware|Blend on 3 + 4', {'out': 'p2', 'in': 'p2', 'mix': 50}),
    ('pedal', 'Hardware|Mono pedal on 3', {'out': 'p2', 'in': 'm3', 'send': -12, 'ret': 6}),
    ('send', 'One way|Send to 3 + 4', {'out': 'p2'}),
    ('synth', 'One way|Synth on input 1 + 2', {'in': 'p1'}),
]

IP = [dial('ch', 'Channel', 1, 16, 1, 'n'), dial('ret', 'Return', -60, 24, 0, 'off'), dial('delay', 'Delay', 0, 500, 0, 'ms')]
ISEL = [choice('port', 'MIDI output', [('off', 'None')], 'off'), choice('in', 'Input', IN, 'off')]
IPRESETS = [('start', 'Not Connected Yet', 'off'), ('one', 'Synth on Input 1 + 2', 'p1'), ('two', 'Synth on Input 3 + 4', 'p2'), ('mono', 'Mono Synth on Input 1', 'm1')]
TIPS = {'port': 'The MIDI output your synth is plugged into', 'in': 'Where the synth comes back into the sound card', 'ch': 'The MIDI channel your synth listens to',
        'ret': 'How loud the synth comes back', 'delay': 'How long notes and sound take. Measure sets it'}
INST = os.path.join(os.path.dirname(PATH), 'inst_presets.json')


def instrument(cat):
    e = {'color': '#c9a06b', 'desc': 'Plays a synth on your desk over MIDI and brings its sound into the song', 'engine': '', 'group': 'Physical', 'kind': 'inst', 'midi': False, 'name': 'Outboard',
         'p': IP, 'presets': [], 'sec': None, 'sel': ISEL, 'tabs': None, 'type': 'outbi', 'viz': False}
    for q in e['p'] + e['sel']:
        q['t'] = TIPS[q['k']]
    at = [i for i, q in enumerate(cat['inst']) if q['type'] == 'outbi']
    if at:
        cat['inst'][at[0]] = e
    else:
        cat['inst'].append(e)
    j = lambda o: json.dumps(o, separators=(',', ':'), ensure_ascii=False)
    base = {'ch': 1, 'ret': 0, 'delay': 0, 'in': 'off'}   # the output stays as it is chosen: a preset does not know what stands on the desk
    text = re.sub(r',\n"outbi":\{"def".*?\n\]\}', '', open(INST, encoding='utf-8').read(), flags=re.S)
    end = text.rstrip()
    rows = ',\n'.join(j({'id': i, 'name': n, 'g': 'Hardware', 'p': {**base, 'in': k}}) for i, n, k in IPRESETS)
    new = end[:-1].rstrip() + ',\n"outbi":{"def":"start","new":%s,"list":[\n%s\n]}' % (j({**base, 'port': 'off'}), rows) + '\n}' + text[len(end):]
    json.loads(new)
    return new


def main():
    cat = json.loads(open(PATH, encoding='utf-8').read())
    new = device('outbd', 'Outboard', '#c9a06b', 'Stereo & utility', 'Sends the track to your hardware and brings it back in time', P, SEL, PRESETS, 'start')
    at = next((i for i, q in enumerate(cat['fx']) if q['type'] == 'outbd'), None)
    was = json.dumps(cat)
    if at is None:
        cat['fx'].insert(next(i for i, q in enumerate(cat['fx']) if q['type'] == 'sdly') + 1, new)
    else:
        cat['fx'][at] = new
    text = instrument(cat)
    changed = json.dumps(cat) != was or text != open(INST, encoding='utf-8').read()
    print(('would change' if '--check' in sys.argv else 'changed') + ': Outboard' if changed else 'nothing to change')
    if changed and '--check' not in sys.argv:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))
        open(INST, 'w', encoding='utf-8').write(text)


if __name__ == '__main__':
    main()
