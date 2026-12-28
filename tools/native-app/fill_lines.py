#!/usr/bin/env python3
"""Writes install.sh and install.ps1 for one release: its tag, version and the checksums of its files.

  fill_lines.py --repo Fortuan-Audio/Fortuan --tag <release tag> --out <dir> <file> [<file> ...]

The files are the release's own downloads on this disk; only their names and contents count. With fortuan-native-manifest.json
among them the Mac's zip is fetched from the address in it (get_zip.py), without it from the release itself. A script whose file is not
there is not written, so no line on the page leads nowhere."""
import argparse, hashlib, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SUMS = {'SUM_MAC': 'Fortuan-Native-mac-universal.zip', 'SUM_DEB': 'Fortuan-Linux.deb', 'SUM_RPM': 'Fortuan-Linux.rpm',
        'SUM_IMG': 'Fortuan-Linux.AppImage', 'SUM_WIN': 'Fortuan-Windows-Setup.exe'}
MANIFEST = 'fortuan-native-manifest.json'


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def fill(text, repo, tag, files, mac_url=None):
    m = re.fullmatch(r'fortuan-(\d+(?:\.\d+)+)-build\d+', tag)
    if not m or not re.fullmatch(r'[\w.-]+/[\w.-]+', repo):
        raise SystemExit(f'not an app release: {repo} {tag}')
    values = {'REPO': repo, 'TAG': tag, 'VERSION': m[1], 'MAC_URL': mac_url or f'https://github.com/{repo}/releases/download/{tag}/{SUMS["SUM_MAC"]}', **{k: files.get(n, '') for k, n in SUMS.items()}}
    return re.sub(r'@([A-Z_]+)@', lambda x: values[x[1]], text)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--repo', required=True); a.add_argument('--tag', required=True); a.add_argument('--out', required=True)
    a.add_argument('files', nargs='+')
    a = a.parse_args()
    files = {os.path.basename(f): sha(f) for f in a.files}
    mac_url = None
    manifest = next((f for f in a.files if os.path.basename(f) == MANIFEST), None)
    if manifest:
        with open(manifest, encoding='utf-8') as f:  # the account's name of today, not the one installed copies are given
            mac_url = re.sub(r'^https://github\.com/[^/]+/[^/]+/', f'https://github.com/{a.repo}/', json.load(f)['url'])
        if not re.fullmatch(r'https://github\.com/[\w./-]+', mac_url):
            raise SystemExit(f'not a download address: {mac_url}')
    os.makedirs(a.out, exist_ok=True)
    for src, needs in (('install.sh', SUMS['SUM_MAC']), ('windows/install.ps1', SUMS['SUM_WIN'])):
        if needs not in files:
            print('not written:', os.path.basename(src), 'without', needs)
            continue
        out = os.path.join(a.out, os.path.basename(src))
        with open(os.path.join(HERE, src), encoding='utf-8') as f, open(out, 'w', encoding='utf-8', newline='\n') as o:
            o.write(fill(f.read(), a.repo, a.tag, files, mac_url))
        print('written:', out)


if __name__ == '__main__':
    main()
