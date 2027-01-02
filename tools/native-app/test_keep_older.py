#!/usr/bin/env python3
"""keep_older.py against a page of releases that is a folder in memory."""
import hashlib, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from keep_older import FIRST, INDEX, LINUX, MAC, MANIFEST, TAG, WIN, keep_older, named

NOTES = '\n'.join(f'v1.{n} Change {n}' for n in range(880, 800, -1))


class Fake:
    def __init__(self):
        self.page, self.broken = {}, None

    def app(self, n, build, manifest=True, apart=False):  # apart: the zips are on "Older versions" from the start
        t = f'fortuan-1.{n}-build{build}'
        f = {MAC: b'mac%d' % build, WIN: b'win%d' % build}
        if manifest:
            e = lambda k: {'url': f'https://github.com/o/r/releases/download/{TAG if apart else t}/{named(k, f"1.{n}", build) if apart else k}', 'size': len(f[k]), 'sha256': hashlib.sha256(f[k]).hexdigest()}
            notes = NOTES[NOTES.index(f'v1.{n} '):]
            f[MANIFEST] = json.dumps({'version': f'1.{n}', 'build': build, 'notes': notes, **e(MAC), 'macx64': e(MAC), 'win': e(WIN)}).encode()
        if apart:
            for k in (MAC, WIN):
                self.page[TAG][named(k, f'1.{n}', build)] = f.pop(k)
        self.page[t] = f
        return t

    def releases(self): return [{'tag': t, 'date': '2026-12-22T10:00:00Z'} for t in self.page]
    def assets(self, tag): return list(self.page[tag])
    def download(self, tag, name, folder):
        if tag == self.broken and name == WIN: raise OSError('no network')
        p = os.path.join(folder, name)
        open(p, 'wb').write(self.page[tag][name])
        return p
    def upload(self, tag, path): self.page[tag][os.path.basename(path)] = open(path, 'rb').read()
    def create(self, tag, target): self.page[tag] = {}
    def drop_asset(self, tag, name): del self.page[tag][name]
    def drop_release(self, tag): del self.page[tag]
    def list(self): return json.loads(self.page[TAG][INDEX])['versions']


fails = 0
def check(ok, what):
    global fails
    fails += not ok
    print('ok  ' if ok else 'FAIL', what)


g = Fake()
g.page['cortex-models'] = {'a': b''}
g.app(805, 300)                       # before updates existed
g.app(812, 356); g.app(815, 370); g.app(815, 378)
new = g.app(821, 455)
keep_older(g, 'o/r', new, 'main', 30)
check(set(g.page) == {'cortex-models', TAG, new}, 'the page has the new build, one "Older versions" and the models')
v = g.list()
check([(e['version'], e['build']) for e in v] == [('1.815', 378), ('1.812', 356)], 'newest first, one build per version, none that cannot update')
check(v[0]['notes'].split('\n') == ['v1.815 Change 815', 'v1.814 Change 814', 'v1.813 Change 813'], 'each version lists what changed since the one before')
check(v[1]['notes'] == 'v1.812 Change 812', 'the first one lists its own changes')
check(set(g.page[TAG]) == {INDEX, *(e[k]['url'].rsplit('/', 1)[1] for e in v for k in ('macx64', 'win'))}, 'exactly the files the list names')
f = g.page[TAG][v[0]['win']['url'].rsplit('/', 1)[1]]
check(f == b'win378' and hashlib.sha256(f).hexdigest() == v[0]['win']['sha256'] and v[0]['url'] == v[0]['macx64']['url'], 'the right file with its checksum')

n2 = g.app(822, 460)
g.broken = new
check(not keep_older(g, 'o/r', n2, 'main', 30) and new in g.page and len(g.list()) == 2, 'a build that could not be moved is not deleted')
g.broken = None
keep_older(g, 'o/r', n2, 'main', 2)
check([e['version'] for e in g.list()] == ['1.821', '1.815'] and new not in g.page, 'the next time it is moved, and the oldest makes room')
check(len(g.page[TAG]) == 5, 'the files that made room are gone')
before = dict(g.page[TAG])
keep_older(g, 'o/r', n2, 'main', 2)
check(g.page[TAG] == before and n2 in g.page, 'nothing to move: nothing changes')
# since 1.869: the zips are there before the release is
n3 = g.app(869, 500, apart=True)
now = [named(k, '1.869', 500) for k in (MAC, WIN)]
keep_older(g, 'o/r', n3, 'main', 30)
check([e['version'] for e in g.list()][0] == '1.822' and n2 not in g.page and all(x in g.page[TAG] for x in now), 'the zips the newest build offers stay, though the list does not name them')
n4 = g.app(870, 510, apart=True)
keep_older(g, 'o/r', n4, 'main', 30)
v = g.list()[0]
check(v['version'] == '1.869' and v['win']['url'].endswith(f'/{TAG}/{now[1]}') and n3 not in g.page, 'its line in the list needs no second upload')
check(hashlib.sha256(g.page[TAG][now[0]]).hexdigest() == v['sha256'] and v['notes'].count('\n') >= 0, 'and names the right file')
g.app(871, 520, apart=True)
n5 = g.app(872, 530, apart=True)
real = Fake.download
Fake.download = lambda s, t, k, f: (_ for _ in ()).throw(OSError('no network')) if t == n5 else real(s, t, k, f)
have = set(g.page[TAG])
keep_older(g, 'o/r', n5, 'main', 1)
check(have <= set(g.page[TAG]), 'when the newest manifest cannot be read, no file is deleted')
Fake.download = real
# a system whose own list is a build ahead of the newest release
g.page[TAG]['ahead-mac.zip'] = b'ahead'
g.page[TAG]['gone.zip'] = b'gone'
g.page['update-lists'] = {'fortuan-native-manifest-mac.json': json.dumps({'url': 'https://github.com/o/r/releases/download/older-versions/ahead-mac.zip'}).encode()}
g.app(873, 540, apart=True)
keep_older(g, 'o/r', g.app(874, 550, apart=True), 'main', 30)
check('ahead-mac.zip' in g.page[TAG] and 'gone.zip' not in g.page[TAG] and 'update-lists' in g.page, 'a file that a system\'s own list names stays')
# a newer run has put its zip there and not yet written its list
early = named(MAC, '1.875', 560)
g.page[TAG][early] = b'early'
keep_older(g, 'o/r', g.app(876, 555, apart=True), 'main', 30)
check(early in g.page[TAG], 'a newer build\'s zip is not deleted before its list names it')

# Linux: the AppImage is on "Older versions" from the start, and stays with its version
g = Fake()
g.page[TAG] = {}
def linux(n, build):
    t = g.app(n, build, apart=True)
    there, data = named(LINUX, f'1.{n}', build), b'lin%d' % build
    g.page[TAG][there] = data
    return t, there
_, a = linux(873, 600)
t, b = linux(874, 610)
g.page['update-lists'] = {'fortuan-native-manifest-linux.json': json.dumps({'linux': {'url': f'https://github.com/o/r/releases/download/{TAG}/{b}'}}).encode()}
keep_older(g, 'o/r', t, 'main', 30)
v = g.list()[0]
check(v['version'] == '1.873' and v['linux']['url'].endswith(a), 'an older version can be gone back to on Linux too')
check(a in g.page[TAG] and b in g.page[TAG], 'both AppImages stay')
check(v['linux']['sha256'] == hashlib.sha256(g.page[TAG][a]).hexdigest(), 'with the checksum of the file that is there')
print(f'{fails} failed')
sys.exit(fails > 0)
