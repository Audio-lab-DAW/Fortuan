#!/usr/bin/env python3
"""Checks that every line of sentences.txt stands in the ORAEC corpus, sign for sign.  check_corpus.py <unpacked https://github.com/oraec/corpus_raw_data>"""
import glob, json, os, re, sys
bad = 0
for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sentences.txt'), encoding='utf-8'):
    if not line.strip() or line[0] == '#': continue
    code, _, _, place, signs = (p.strip() for p in line.split('|'))
    text = place.split('-')[0]
    with open(glob.glob(f'{sys.argv[1]}/**/{text}.json', recursive=True)[0], encoding='utf-8') as f: sentences = json.load(f)[text]['sentences']
    real = next(''.join(re.sub(r'<.*?>', '', t.get('hiero', '')) for t in s['token']) for s in sentences if s['token'][0]['token'].rsplit('-', 1)[0] == place)
    ok = re.sub(r'[-:*()]', '', signs) in real; bad += not ok
    print('ok ' if ok else 'NOT', code, place, '' if ok else real)
sys.exit(bad > 0)
