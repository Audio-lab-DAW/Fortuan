#!/usr/bin/env python3
"""Material (30 Dec 2026, native/engine/core/dev_matr.h): its entry in native/app/devices/catalog.json.

  python3 tools/native-lab/material_device.py            puts it in, or brings it up to what stands here
  python3 tools/native-lab/material_device.py --check    only says what would change

catalog.json is one line: on a conflict take the other side's file and run this again."""
import json
import sys

from creative_time import PATH, choice, device, dial

MATERIAL = device(
    'matr', 'Material', '#7fd1c1', 'Modulation',
    'Any sound bigger, smaller, or made of wood, metal, glass, skin or tin, with no delay; the pitch stays',
    [dial('size', 'Size', -100, 100, 0, '%'), dial('repeat', 'Repeat', 1, 16, 1, 'n'), dial('amount', 'Material', 0, 100, 40, '%'), dial('ring', 'Ring', 0, 100, 50, '%'),
     dial('shake', 'Shake', 0, 100, 0, '%'), dial('speed', 'Shake speed', 0.2, 4000, 30, 'Hz', 1),
     dial('mix', 'Mix', 0, 100, 100, '%'), dial('out', 'Output', -24, 24, 0, 'dB')],
    [choice('body', 'Made of', [('wood', 'Wood'), ('metal', 'Metal'), ('glass', 'Glass'), ('skin', 'Skin'), ('tin', 'Tin')], 'wood'),
     choice('order', 'Pieces', [('forward', 'Forward'), ('back', 'Every other backwards'), ('chance', 'By chance')], 'forward')],
    [('wooden', 'Material|Built of wood', dict(amount=55)),
     ('bells', 'Material|Turned into bells', dict(body='metal', size=-35, amount=65, ring=70)),
     ('crystal', 'Material|Thin glass', dict(body='glass', size=-20, amount=55, ring=60)),
     ('drumhead', 'Material|Stretched skin', dict(body='skin', size=15, amount=60)),
     ('can', 'Material|Inside a tin can', dict(body='tin', size=-25, amount=70, ring=55)),
     ('giant', 'Size|A giant', dict(size=65, amount=25, ring=60)),
     ('tiny', 'Size|Very small', dict(size=-70, amount=15, body='tin', ring=40)),
     ('held', 'Pieces|Held still for a moment', dict(repeat=5, amount=20, body='glass')),
     ('rebuilt', 'Pieces|Put together again', dict(order='chance', repeat=2, size=-25, amount=30, body='metal', ring=35)),
     ('reversed', 'Pieces|Half of it backwards', dict(order='back', size=20, amount=20)),
     ('flutter', 'Shake|Slow flutter', dict(shake=45, speed=5, amount=25)),
     ('froth', 'Shake|Rough and alive', dict(shake=70, speed=180, size=-15, amount=30, body='metal', ring=30))],
    'wooden')


def main():
    check = '--check' in sys.argv
    cat = json.loads(open(PATH, encoding='utf-8').read())
    i = next((i for i, q in enumerate(cat['fx']) if q['type'] == 'matr'), None)
    if i is not None and cat['fx'][i] == MATERIAL:
        print('changed: nothing')
        return
    if i is None:
        cat['fx'].append(MATERIAL)
    else:
        cat['fx'][i] = MATERIAL
    print(('would change: ' if check else 'changed: ') + 'Material')
    if not check:
        open(PATH, 'w', encoding='utf-8').write(json.dumps(cat, separators=(',', ':'), ensure_ascii=False))


if __name__ == '__main__':
    main()
