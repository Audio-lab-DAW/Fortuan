#!/usr/bin/env python3
"""Runs the app's checks side by side (docs/native-ui/checks.md).

  run_checks.py tools/native-app/checks-linux.sh [-j N] [--only WORD]

The list file holds groups. A group starts with a line '=== name'; the lines below it are bash, run as one script
(stops at the first command that fails), so what must follow each other stands in one group.
'=== [first] name' runs before everything else, '=== [alone] name' after it, by itself: checks that measure time.
Every group runs even when another failed; the failed ones are named at the end.
"""
import argparse, concurrent.futures, os, subprocess, sys, tempfile, time


def read(path):
    groups = []
    for line in open(path, encoding='utf-8'):
        if line.startswith('=== '):
            name = line[4:].strip()
            kind = 'side'
            for k in ('first', 'alone'):
                if name.startswith(f'[{k}] '):
                    kind, name = k, name[len(k) + 3:]
            groups.append([kind, name, []])
        elif groups:
            groups[-1][2].append(line)
    return groups


def run(group, tmp, number):
    kind, name, lines = group
    env = dict(os.environ, GITHUB_STEP_SUMMARY=os.path.join(tmp, f'{number}.md'))
    log = os.path.join(tmp, f'{number}.log')
    start = time.time()
    with open(log, 'wb') as out:
        code = subprocess.run(['bash', '-eo', 'pipefail', '-c', ''.join(lines)], env=env, stdout=out,
                              stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL).returncode
    return number, code, time.time() - start


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('list')
    ap.add_argument('-j', type=int, default=os.cpu_count() or 2)
    ap.add_argument('--only', help='only groups whose name holds this (the [first] ones run too)')
    a = ap.parse_args()
    groups = read(a.list)
    if a.only:
        groups = [g for g in groups if g[0] == 'first' or a.only.lower() in g[1].lower()]
    os.makedirs('nui-out', exist_ok=True)  # the checks write here
    failed, times = [], []
    with tempfile.TemporaryDirectory() as tmp:
        def show(result):
            n, code, secs = result
            name = groups[n][1]
            times.append((secs, name))
            if code:
                failed.append(name)
            print(f"::group::{'FAILED ' if code else ''}{name} ({secs:.0f} s)")
            sys.stdout.flush()
            sys.stdout.buffer.write(open(os.path.join(tmp, f'{n}.log'), 'rb').read())
            print('\n::endgroup::')
            if code:
                print(f'::error title=check failed::{name} (exit {code})')
            sys.stdout.flush()

        for n, g in enumerate(groups):
            if g[0] == 'first':
                show(run(g, tmp, n))
        if not failed:
            with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
                jobs = [pool.submit(run, g, tmp, n) for n, g in enumerate(groups) if g[0] == 'side']
                for job in concurrent.futures.as_completed(jobs):
                    show(job.result())
            for n, g in enumerate(groups):
                if g[0] == 'alone':
                    show(run(g, tmp, n))
        summary = os.environ.get('GITHUB_STEP_SUMMARY')
        if summary:
            with open(summary, 'ab') as out:
                for n in range(len(groups)):
                    part = os.path.join(tmp, f'{n}.md')
                    if os.path.exists(part):
                        out.write(open(part, 'rb').read())
    print('Slowest:', ', '.join(f'{n} {s:.0f} s' for s, n in sorted(times, reverse=True)[:8]))
    if failed:
        print(f'{len(failed)} of {len(groups)} groups failed: ' + '; '.join(failed))
        return 1
    print(f'all {len(groups)} groups passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
