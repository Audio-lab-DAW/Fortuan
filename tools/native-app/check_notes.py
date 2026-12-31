#!/usr/bin/env python3
"""Checks the signs in native/app/res/update-notes.txt (docs/design/change-notes.md). From 1.863 on every line has one:

  v1.869 [new! Mixer] Volume from the button. Drag or scroll over a track there.

  check_notes.py [--manifest FILE]    also checks a finished manifest: no sign may reach "notes" (copies up to 1.868 show it as it is)
"""
import json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
NOTES = os.path.join(ROOT, 'native', 'app', 'res', 'update-notes.txt')
AREAS = ('Tracks', 'Clips', 'Notes', 'Automation', 'Mixer', 'Instruments', 'Effects', 'Browser', 'Map', 'Live', 'Playing', 'Sound',
         'Controllers', 'Plug-ins', 'Files', 'Export', 'Look', 'Mouse and keys', 'Help', 'Speed', 'Updates', 'Fortuan OS')
SYSTEMS = ('Windows', 'Mac', 'Linux')  # "[fixed Sound, Windows]": only they see the line
SIGN = re.compile(r'\[(new|better|fixed)(!?) ([^\]]+)\] ')
NAME, DETAIL, BIG = 48, 180, 4  # letters in the name, letters after it, big changes in one version


def plain(line):
    """The line without its sign."""
    return re.sub(r'^(v[\d.]+ )\[(?:new|better|fixed)!? [^\]]+\] ', r'\1', line)


def errors(text, first=(1, 863)):
    bad, big = [], {}
    for no, l in enumerate(text.split('\n'), 1):
        m = re.match(r'v(\d+(?:\.\d+)+) (.*)', l)
        if not m or tuple(map(int, m[1].split('.'))) < first:
            continue
        s = SIGN.match(m[2])
        if not s:
            bad.append(f'{no}: no sign like "[new Mixer]": {l[:80]}')
            continue
        name, _, detail = m[2][s.end():].partition('. ')
        area, _, system = s[3].partition(', ')
        if system and system not in SYSTEMS:
            bad.append(f'{no}: "{system}" is no system. Use one of: {", ".join(SYSTEMS)}')
        if not detail and tuple(map(int, m[1].split('.'))) >= (1, 873):
            bad.append(f'{no}: a sentence is missing after the name: {name}')
        if area not in AREAS:
            bad.append(f'{no}: "{area}" is no part of the app. Use one of: {", ".join(AREAS)}')
        if len(name.rstrip('.')) > NAME:
            bad.append(f'{no}: the name has {len(name)} letters, at most {NAME}: {name}')
        if len(detail) > DETAIL:
            bad.append(f'{no}: {len(detail)} letters after the name, at most {DETAIL}: {name}')
        if s[2]:
            big[m[1]] = big.get(m[1], 0) + 1
    return bad + [f'v{v}: {n} big changes, at most {BIG}' for v, n in big.items() if n > BIG]


GUIDES = os.path.join(ROOT, 'native', 'app', 'res', 'update-guides.txt')
SIGNS = ('add', 'click', 'menu', 'drag', 'play', 'stop', 'listen', 'settings')
WORDS = 40  # letters of a step


def guide_errors(notes, text, first=(1, 870)):
    """Every big change from 1.870 on says how it works."""
    guides, name, bad = {}, None, []
    for no, l in enumerate(text.split('\n'), 1):
        if l.startswith('== '):
            name = l[3:].strip()
            guides[name] = []
        elif l and not l.startswith('#'):
            sign, _, words = l.partition(': ')
            if name is None or not words:
                bad.append('update-guides.txt %d: not "sign: words" under a "== name"' % no)
            elif sign != 'show':
                if sign not in SIGNS:
                    bad.append('update-guides.txt %d: no sign "%s"' % (no, sign))
                if len(words) > WORDS:
                    bad.append('update-guides.txt %d: %d letters, %d at most' % (no, len(words), WORDS))
                guides[name].append(words)
    for l in notes.split('\n'):
        m = re.match(r'v([\d.]+) \[(?:new|better|fixed)! [^\]]+\] (.*)', l)
        if m and tuple(map(int, m[1].split('.'))) >= first:
            title = m[2].split('. ')[0].rstrip('.')
            if not 2 <= len(guides.get(title, [])) <= 4:
                bad.append('update-guides.txt: the big change "%s" needs 2 to 4 steps that say how it works' % title)
    return bad


def main():
    with open(NOTES, encoding='utf-8') as f:
        text = f.read()
    bad = errors(text)
    with open(GUIDES, encoding='utf-8') as f:
        bad += guide_errors(text, f.read())
    for path, name in ((os.path.join(ROOT, 'native', 'app', 'frame', 'changes.cpp'), 'changes.cpp'), (os.path.join(ROOT, 'docs', 'design', 'change-notes.md'), 'change-notes.md')):
        with open(path, encoding='utf-8') as f:
            src = f.read()
        bad += [f'{name} does not know the part "{a}"' for a in AREAS if (f'{{"{a}", "' if name.endswith('.cpp') else f'`{a}`') not in src]
    if '--manifest' in sys.argv:
        with open(sys.argv[sys.argv.index('--manifest') + 1], encoding='utf-8') as f:
            m = json.load(f)
        bad += [f'the manifest\'s notes carry a sign: {l[:80]}' for l in m['notes'].split('\n') if SIGN.search(l)]
        if [plain(l) for l in m['changes'].split('\n')] != m['notes'].split('\n'):
            bad.append('the manifest\'s changes and notes differ')
    for b in bad:
        print(f'::error title=Update notes::{b}' if os.environ.get('GITHUB_ACTIONS') else b)
    print('update notes:', 'all right' if not bad else f'{len(bad)} to repair')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
