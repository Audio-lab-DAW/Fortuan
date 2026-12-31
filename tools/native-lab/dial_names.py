#!/usr/bin/env python3
"""Gives every dial that does the same job the same name, as Ilja picks it in Dial Lab.

dial_concepts.json: "names" = the picked names (concept -> name), "dials" = which dials do that job (device.key),
"own" = one dial's whole name, taken as it stands.
Only the shown name changes; keys, songs, presets and automation stay. Run it again after a pick, or after a merge
conflict in catalog.json. --check changes nothing and lists dials that still carry another name.

A dial keeps its own name when the new one would stand twice on its device; a part's mark stays: "A level" -> "A volume".
"""
import json, os, re, sys
H = os.path.dirname(os.path.abspath(__file__)); CAT = os.path.join(H, '../../native/app/devices/catalog.json')
MARK = re.compile(r'^(?:([AB]|Env|Wet|Filter) (?=\w)|)(.*?)( [0-9#]+)?$')
KEEP = {'Filter drive', 'Filter cutoff', 'Wet low cut', 'LFO 1 speed', 'Echo feedback'}   # they say which part they belong to


def main():
    conf = json.load(open(os.path.join(H, 'dial_concepts.json'))); raw = open(CAT, encoding='utf-8').read(); cat = json.loads(raw)
    # the file is one line per kind of writer: change labels in the text, so that the diff holds nothing else
    want = {}
    for c, name in conf['names'].items():
        for d in conf['dials'].get(c, []): want[d] = name
    done, kept = [], []
    for kind in ('fx', 'inst'):
        for e in cat[kind]:
            ps = {p['k']: p for p in e.get('p') or []}; plan = {}
            for k, p in ps.items():
                name = want.get(f"{e['type']}@{kind}.{k}") or want.get(f"{e['type']}.{k}")
                own = conf['own'].get(f"{e['type']}.{k}")
                if own:
                    if own != p['l']: plan[k] = own
                    continue
                if not name or p['l'] in KEEP: continue
                pre, _, num = MARK.match(p['l']).groups()
                new = (f'{pre} {name[0].lower() + name[1:] if name[:2] != "LF" else name}' if pre else name) + (num or '')
                if new != p['l']: plan[k] = new
            now = {k: plan.get(k, p['l']) for k, p in ps.items()}; was = {k: p['l'].lower() for k, p in ps.items()}
            for k, new in plan.items():
                twins = [q for q in ps if q != k and now[q].lower() == new.lower() and was[q] != was[k]]
                (kept if twins else done).append((kind, e['type'], k, ps[k]['l'], new))
                if twins: now[k] = ps[k]['l']
                else: ps[k]['l'] = new
    for x in done: print('%s %s.%s: %s -> %s' % x)
    for x in kept: print('kept, the name is taken: %s %s.%s: %s (%s)' % x)
    print(len(done), 'renamed,', len(kept), 'kept')
    if '--check' in sys.argv: return 1 if done else 0
    out = json.dumps(cat, ensure_ascii=False, separators=(',', ':'))
    open(CAT, 'w', encoding='utf-8').write(out + ('\n' if raw.endswith('\n') else ''))
    return 0


if __name__ == '__main__': sys.exit(main())
