#!/usr/bin/env python3
"""Menu entries and headings show in Title Case (Ilja, 26 Dec 2026, pick CS2). The source keeps sentence case (tests,
lessons and settings find entries by those names); a menu paints the words from core/ui/menu_caps.inc. --fix remakes
that table from the menu literals. Run it after adding or renaming a menu entry."""
import os, re, sys

ROOT = os.path.join(os.path.dirname(__file__), '..', '..', 'native', 'app')
SMALL = {'a', 'an', 'the', 'and', 'or', 'of', 'in', 'on', 'to', 'at', 'by', 'for', 'with', 'as', 'per'}
# units and words that are written small wherever they stand
KEEP = {'dB', 'ms', 'st', 'px', 'kHz', 'x', 'vs'}
LIT = r'"(?:[^"\\\n]|\\.)*"'
# where a menu entry or heading gets its words: the literals up to the next comma are its label
START = re.compile(r'(?:\bMenuItem(?:\s+\w+)?\s*\{|\b(?:act|tickItem|choice|item|entry|head|tick)\(|push_back\(\{(?=[^\n]*(?:\[|with\()))\s*')

def title(s):
    words = s.split(' ')
    real = [i for i, w in enumerate(words) if w]
    quoted = False
    for i in real:
        w = words[i]
        inside = quoted
        for c in re.findall(r'\\"|\\xE2\\x80\\x9C|\\xE2\\x80\\x9D|“|”', w):
            quoted = True if c.endswith('9C') or c == '“' else False if c.endswith('9D') or c == '”' else not quoted
        bare = w.lstrip('(')
        if inside or bare in KEEP or not re.match(r'[a-z]', bare):
            continue
        # a piece that is joined to more words has its first or last word in the middle of the entry
        edge = (i == real[0] and not s.startswith(' ')) or (i == real[-1] and not s.endswith(' '))
        if w in SMALL and not edge and not w.startswith('('):
            continue
        words[i] = w[:len(w) - len(bare)] + bare[0].upper() + bare[1:]
    return ' '.join(words)

def label_spans(src):
    """(start, end) of every literal that is part of a menu label."""
    names = set(re.findall(r'\bMenuItem\s+(\w+)', src))
    starts = [m.end() for m in START.finditer(src)]
    if names:
        starts += [m.end() for m in re.finditer(r'\b(?:%s)\.label\s*=\s*' % '|'.join(names), src)]
    for at in starts:
        depth, i = 0, at
        while i < len(src) and i < at + 300:
            c = src[i]
            if c == '"':
                m = re.compile(LIT).match(src, i)
                if not m: break
                # only the words themselves: not a key compared with, not an argument of a call
                before = src[at:i].rstrip()
                if depth == 0 and not before.endswith(('==', '!=')):
                    yield m.start() + 1, m.end() - 1
                i = m.end(); continue
            if c in '([{': depth += 1
            elif c in ')]}':
                if depth == 0: break
                depth -= 1
            elif (c in ',;' and depth == 0): break
            i += 1

TABLE = os.path.join(ROOT, 'core', 'ui', 'menu_caps.inc')

def files():
    for d, _, fs in os.walk(ROOT):
        if 'third_party' in d or os.sep + 'tests' in d: continue
        for f in fs:
            if f.endswith(('.cpp', '.h', '.mm')):
                yield os.path.join(d, f)

def table():
    found = {}
    for p in files():
        src = open(p, encoding='utf-8').read()
        if 'MenuItem' not in src: continue
        for a, b in set(label_spans(src)):
            old = src[a:b]
            # a label is words that begin with a capital, or a piece joined to one; a tool or command id is not
            if re.match(r'[A-Z ]', old) and title(old) != old:
                found[old] = title(old)
    rows = ''.join(f'    {{"{o}", "{n}"}},\n' for o, n in sorted(found.items()))
    return ('// Made by tools/native-app/check_capitals.py --fix. Do not edit.\n' + rows), len(found)

def main():
    text, n = table()
    old = open(TABLE, encoding='utf-8').read() if os.path.exists(TABLE) else ''
    if '--fix' in sys.argv:
        open(TABLE, 'w', encoding='utf-8').write(text)
        print(f'{n} menu labels in {os.path.relpath(TABLE)}')
        return 0
    print('menu_caps.inc is up to date' if text == old else 'menu_caps.inc is old: run check_capitals.py --fix')
    return 0 if text == old else 1

sys.exit(main())
