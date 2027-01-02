#!/usr/bin/env python3
"""Is anything ready still waiting? (Ilja, 2 Jan 2027: what is ready is released at once.)

Two things are looked for, each one a line:
- a system (Mac, Windows, Linux) that GitLab built half an hour ago or more, with a higher build than people can get;
- work in an open pull request nobody has touched for hours (a draft counts: "waits for a builder" is still waiting).

watch.py runs this too. Alone:  python3 tools/release-watch/nothing_waits.py
Exit 1 when something waits."""
import json, subprocess, sys, urllib.request
from datetime import datetime, timedelta, timezone

REPO = 'Fortuan421/Fortuan'
GITLAB = 'https://gitlab.com/api/v4/projects/fortuan%2Ffortuan-app'
SYSTEMS = {'mac': 'mac', 'windows': 'win', 'linux': 'linux'}
BUILT_FOR = timedelta(minutes=30)
READY_FOR, DRAFT_FOR = timedelta(hours=3), timedelta(hours=12)


def when(text):
    return datetime.fromisoformat(text.replace('Z', '+00:00'))


def unpublished(jobs, published, now):
    """jobs: (system, build, finished, ref). The newest build of each system that is not out."""
    newest = {}
    for system, build, finished, ref in jobs:
        if build > published.get(system, 0) and now - when(finished) >= BUILT_FOR and build > newest.get(system, (0,))[0]:
            newest[system] = (build, ref)
    return [f'{s}: build {b} ({ref}) passed on GitLab and is not released (out: {published.get(s, 0)})'
            for s, (b, ref) in sorted(newest.items())]


def idle(pulls, now):
    ready = [p['number'] for p in pulls if not p['draft'] and now - when(p['updated_at']) >= READY_FOR]
    draft = [p['number'] for p in pulls if p['draft'] and now - when(p['updated_at']) >= DRAFT_FOR]
    out = []
    for label, found, hours in (('ready', ready, 3), ('draft', draft, 12)):
        if found:
            out.append(f'{len(found)} {label} pull request(s) untouched for {hours} hours or more: '
                       + ', '.join(f'#{n}' for n in sorted(found)))
    return out


def gh(path):
    return json.loads(subprocess.run(['gh', 'api', f'repos/{REPO}/{path}'], check=True, capture_output=True, text=True).stdout)


def get(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        return json.load(r)


def published_builds():
    """The highest build each system can get: the Latest release, or the system's own list."""
    rel = gh('releases/latest')
    build = int(rel['tag_name'].rsplit('build', 1)[1])
    out = {s: build for s in SYSTEMS.values()}
    try:
        assets = gh('releases/tags/update-lists')['assets']
    except subprocess.CalledProcessError as e:
        if 'Not Found' not in e.stderr:
            raise
        return out
    for a in assets:
        system = a['name'].rsplit('-', 1)[-1].removesuffix('.json')
        if system in out:
            m = json.loads(subprocess.run(['gh', 'api', f'repos/{REPO}/releases/assets/{a["id"]}', '-H',
                                           'Accept: application/octet-stream'], check=True, capture_output=True, text=True).stdout)
            out[system] = max(out[system], m['build'])
    return out


def gitlab_jobs():
    for p in get(f'{GITLAB}/pipelines?per_page=10'):
        for j in get(f'{GITLAB}/pipelines/{p["id"]}/jobs?per_page=100'):
            if j['name'] in SYSTEMS and j['status'] == 'success':
                yield SYSTEMS[j['name']], 2000 + p['iid'], j['finished_at'], p['ref']


def look():
    now, out = datetime.now(timezone.utc), []
    # each half on its own: one source that does not answer must not hide the other
    for name, half in (('builds', lambda: unpublished(list(gitlab_jobs()), published_builds(), now)),
                       ('pull requests', lambda: idle(gh('pulls?state=open&per_page=100'), now))):
        try:
            out += half()
        except Exception as e:  # noqa: BLE001 - a check that cannot look says so, it never says all clear
            out.append(f'Could not check waiting {name}: {e}')
    return out


if __name__ == '__main__':
    lines = look()
    print('\n'.join(lines) or 'Nothing waits.')
    sys.exit(1 if lines else 0)
