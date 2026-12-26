#!/usr/bin/env python3
"""Menu entries and headings take Title Case (Ilja, 26 Dec 2026, pick CS2). Lists what doesn't; --fix rewrites
it, in the tests that press an entry by its name too. Only string literals are touched, never a typed name."""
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

def files(tests):
    for d, _, fs in os.walk(ROOT):
        if 'third_party' in d: continue
        for f in fs:
            p = os.path.join(d, f)
            if f.endswith(('.cpp', '.h', '.mm', '.inc')) and (os.sep + 'tests' + os.sep in p) == tests:
                yield p

def main():
    fix, changes = '--fix' in sys.argv, {}
    for p in files(False):
        src = open(p, encoding='utf-8').read()
        if 'MenuItem' not in src: continue
        spans = sorted(set(label_spans(src)), reverse=True)
        out = src
        for a, b in spans:
            old = src[a:b]
            # a label is words that begin with a capital; a tool or command id does not
            if not re.match(r'[A-Z ]', old) or title(old) == old: continue
            changes.setdefault(old, title(old))
            out = out[:a] + title(old) + out[b:]
        if fix and out != src:
            open(p, 'w', encoding='utf-8').write(out)
    if fix:
        for p in files(True):
            src = open(p, encoding='utf-8').read()
            out = re.sub(LIT, lambda m: '"' + changes.get(m[0][1:-1], m[0][1:-1]) + '"', src)
            if out != src: open(p, 'w', encoding='utf-8').write(out)
    for old, new in sorted(changes.items()):
        print(f'{old}  ->  {new}')
    print(f'{len(changes)} menu labels {"capitalised" if fix else "to capitalise"}')
    return 0 if fix or not changes else 1

sys.exit(main())
