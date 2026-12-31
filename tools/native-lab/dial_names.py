#!/usr/bin/env python3
"""Gives every dial that does the same job the same name, as Ilja picks it in Dial Lab.

dial_concepts.json: "names" = the picked names (concept -> name), "dials" = which dials do that job (device.key),
"own" = one dial's whole name, taken as it stands.
"gone" = dials that did the same as another one: they leave the device, and the presets carry their share on the other dial.
The engine still reads them, so older songs sound as before.
Only the shown name changes; keys, songs, presets and automation stay. Run it again after a pick, or after a merge
conflict in catalog.json. --check changes nothing and lists dials that still carry another name.

A dial keeps its own name when the new one would stand twice on its device; a part's mark stays: "A level" -> "A volume".
"""
import json, math, os, re, sys
H = os.path.dirname(os.path.abspath(__file__)); CAT = os.path.join(H, '../../native/app/devices/catalog.json')
MARK = re.compile(r'^(?:([AB]|Env|Wet|Filter) (?=\w)|)(.*?)( [0-9#]+)?$')
KEEP = {'Filter drive', 'Filter cutoff', 'Wet low cut', 'LFO 1 speed', 'Echo feedback'}   # they say which part they belong to


def carry(t, v):
    """A preset's share of a dial that is gone goes to the dial that does the same. True if something changed."""
    if t == 'rmat' and v.get('size', 1) != 1:   # times the frequency = semitones
        st = v.get('tune', 0) + v.get('fine', 0) / 100 + 12 * math.log2(v['size']); v['tune'] = max(-36, min(36, round(st))); v['fine'] = round((st - v['tune']) * 100, 2); v['size'] = 1
        return True
    if t == 'etape' and v.get('lheat', 50) != 50 and v.get('warm', 35) * v['lheat'] / 50 <= 100:
        v['warm'] = round(v.get('warm', 35) * v['lheat'] / 50, 2); v['lheat'] = 50
        return True
    return False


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
    moved = 0
    for kind in ('fx', 'inst'):
        for e in cat[kind]:
            gone = {g.split('.')[1] for g in conf['gone'] if g.split('.')[0] == e['type']}
            if not gone: continue
            left = [p for p in e['p'] if p['k'] not in gone]; moved += len(e['p']) - len(left); e['p'] = left
            for q in e.get('sec') or []: q['p'] = [k for k in q['p'] if k not in gone]
            moved += sum(carry(e['type'], p['v']) for p in e.get('presets') or [] if isinstance(p.get('v'), dict))
    # the instruments' presets: one line each, only the changed ones are written again
    INST = os.path.join(os.path.dirname(CAT), 'inst_presets.json'); lines = open(INST, encoding='utf-8').read().split('\n'); t, touched = '', 0
    for i, l in enumerate(lines):
        if m := re.match(r'"(\w+)":\{', l): t = m[1]
        if t in ('rmat', 'etape') and l.startswith('{"id"'):
            tail = ',' if l.endswith(',') else ''; body = l[:len(l) - len(tail)]; end = ''
            while body.endswith((']', '}')) :
                try: o = json.loads(body); break
                except ValueError: end = body[-1] + end; body = body[:-1]
            else: raise SystemExit('cannot read a preset of ' + t)
            if carry(t, o['p']): lines[i] = json.dumps(o, ensure_ascii=False, separators=(',', ':')) + end + tail; touched += 1
    for x in done: print('%s %s.%s: %s -> %s' % x)
    for x in kept: print('kept, the name is taken: %s %s.%s: %s (%s)' % x)
    print(len(done), 'renamed,', len(kept), 'kept,', moved + touched, 'joined')
    if '--check' in sys.argv: return 1 if done or moved or touched else 0
    if touched: open(INST, 'w', encoding='utf-8').write('\n'.join(lines))
    out = json.dumps(cat, ensure_ascii=False, separators=(',', ':'))
    open(CAT, 'w', encoding='utf-8').write(out + ('\n' if raw.endswith('\n') else ''))
    return 0


if __name__ == '__main__': sys.exit(main())
