#!/usr/bin/env python3
"""Fetches a published build's own zips, wherever its manifest says they are.

  get_zip.py --repo Fortuan-Audio/Fortuan [--tag fortuan-1.869-build1730] --dir dist mac win

Since 1.869 the two zips of the app's own updates are not on the release's page but on the release "Older versions"
(Ilja's names line of 26 Dec 2026, UZ3). The manifest names their address, for older builds too. They get their plain names
in --dir, next to the manifest, and are refused when size or checksum differ."""
import argparse, hashlib, json, os, re, subprocess, sys

MANIFEST = 'fortuan-native-manifest.json'
NAMES = {'mac': 'Fortuan-Native-mac-universal.zip', 'win': 'Fortuan-Native-windows-x64.zip'}


def place(url):
    """(release tag, file name) of a download address. The account in it may be the one before a rename."""
    m = re.fullmatch(r'https://github\.com/[\w.-]+/[\w.-]+/releases/download/([\w.-]+)/([\w.-]+)', url)
    if not m:
        raise ValueError(f'not a file of a release: {url}')
    return m[1], m[2]


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def fetch(repo, tag, name, folder):
    out = os.path.join(folder, name)
    where = f'download/{tag}' if tag else 'latest/download'
    subprocess.run(['curl', '-fsSL', '--retry', '5', '--retry-all-errors', '-o', out, f'https://github.com/{repo}/releases/{where}/{name}'], check=True)
    return out


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--repo', required=True); a.add_argument('--tag'); a.add_argument('--dir', required=True)
    a.add_argument('which', nargs='+', choices=list(NAMES))
    a = a.parse_args()
    os.makedirs(a.dir, exist_ok=True)
    with open(fetch(a.repo, a.tag, MANIFEST, a.dir), encoding='utf-8') as f:
        m = json.load(f)
    for w in a.which:
        block = m['win'] if w == 'win' else m
        got = fetch(a.repo, *place(block['url']), a.dir)
        if os.path.getsize(got) != block['size'] or sha(got) != block['sha256']:
            sys.exit(f'{got} differs from its manifest')
        os.replace(got, os.path.join(a.dir, NAMES[w]))
        print(NAMES[w], 'from', block['url'])


if __name__ == '__main__':
    main()
