#!/usr/bin/env python3
"""Factory effect presets whose values went with a repair of the effect, so that they sound as loud as before (27 Dec 2026).

  python3 tools/native-lab/fx_presets_repaired.py            writes the values into native/app/devices/catalog.json
  python3 tools/native-lab/fx_presets_repaired.py --check    says what differs, writes nothing

catalog.json is one line, so two branches that change it always conflict: take the other side's file, then run this again."""
import json, os, sys

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'app', 'devices', 'catalog.json')

REPAIRED = {
 # the bass is there now (it was 5 dB short), measured on music and pink noise
 'fshift': {
  'barber': {'out': -1.6}, 'small': {'out': 3.0}, 'detune': {'out': 2.5}, 'wob': {'out': 2.3}, 'up50': {'out': -0.8},
  'dn80': {'out': -0.2}, 'harm': {'out': 2.0}, 'spiral': {'out': 0.1}, 'riser': {'out': 0.1}, 'both': {'out': 2.6},
  'drone': {'out': -0.6}, 'phase': {'out': 2.2}, 'psyfx': {'out': 1.1}, 'm-down-spec': {'out': 0}, 'm-up-1k': {'out': 1.6},
  'm-down-400': {'out': 0.8}, 'm-fast-lfo': {'out': 0.8}, 'm-siren': {'out': -0.1}, 'm-wide-lfo': {'out': 1.4}, 'm-neg-spiral': {'out': -0.5},
  'm-max-fb': {'out': -5.1},
 },
 # Drive's make-up is no longer on the dry side: the same sound with the dials where they belong
 'afilt': {'m-parallel-bp': {'mix': 53.8, 'out': 2.3}},
}

if __name__ == '__main__':
    data = json.load(open(PATH, encoding='utf-8')); n = 0
    for fx in data['fx']:
        for p in fx.get('presets') or []:
            for k, v in REPAIRED.get(fx['type'], {}).get(p.get('id'), {}).items():
                if p['v'].get(k) != v: print(fx['type'], p['id'], k, p['v'].get(k), '->', v); p['v'][k] = v; n += 1
    print(n, 'values differ')
    if n and '--check' not in sys.argv: open(PATH, 'w', encoding='utf-8').write(json.dumps(data, ensure_ascii=False, separators=(',', ':')))
