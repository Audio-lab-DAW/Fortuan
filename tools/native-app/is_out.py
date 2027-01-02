#!/usr/bin/env python3
"""Can people already get this version on this system?  is_out.py mac|win|linux 1.873   -> exit 0 = yes, 1 = no.

Mac and Windows have an update list of their own on the release "update-lists". Linux has none: there the release marked
Latest counts, when it is this version and holds the Linux app. A question that gets no answer counts as "no": building
once too often is better than never."""
import json, sys, urllib.error, urllib.request

BASE = 'https://github.com/Fortuan421/Fortuan/releases'


def fetch(url, text=True):
    """(the address it ended at, the text), or None when there is no such file. Without text only the first byte is
    asked for: GitHub's file store refuses HEAD."""
    try:
        with urllib.request.urlopen(urllib.request.Request(url, headers={} if text else {'Range': 'bytes=0-0'}), timeout=60) as r:
            return r.url, r.read().decode('utf-8', 'replace') if text else ''
    except (urllib.error.URLError, TimeoutError) as e:
        print(f'is_out: {url}: {e}', file=sys.stderr)
        return None


def is_out(system, version, fetch=fetch):
    if system == 'linux':
        got = fetch(f'{BASE}/latest', False)
        tag = got[0].rstrip('/').rsplit('/', 1)[-1] if got else ''
        return tag.startswith(f'fortuan-{version}-build') and fetch(f'{BASE}/download/{tag}/Fortuan-Linux.AppImage', False) is not None
    got = fetch(f'{BASE}/download/update-lists/fortuan-native-manifest-{system}.json')
    try:
        return bool(got) and json.loads(got[1])['version'] == version
    except (ValueError, KeyError, TypeError):
        return False


if __name__ == '__main__':
    out = is_out(sys.argv[1], sys.argv[2])
    print(f'{sys.argv[1]} {sys.argv[2]}: {"out" if out else "not out"}')
    sys.exit(0 if out else 1)
