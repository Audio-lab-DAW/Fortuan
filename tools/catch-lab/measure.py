#!/usr/bin/env python3
"""How well Catch's ear (ear_run) hears: measure.py EAR_RUN SOUNDS_DIR [ear_run's settings]. SOUNDS_DIR holds .npz files with x (22050 Hz) and n
(start, end, note, string). F: 100 = every note found, none made up; a note counts when it is found from 20 ms before to 50 ms after its start (`late`: 80)."""
import sys, glob, subprocess, numpy as np, os
from multiprocessing.pool import ThreadPool
run, d, opt = sys.argv[1], sys.argv[2], sys.argv[3:]
def hear(x): 
    r = subprocess.run([run, '22050', *opt], input=np.asarray(x, 'f4').tobytes(), capture_output=True); sys.stderr.write('') ; hear.info = r.stderr.decode()
    return [(float(a[1]), int(a[2])) for a in (l.split() for l in r.stdout.decode().splitlines()) if a[0] == 'on']
def match(E, n, lo, hi):
    used = set(); dl = []; gh = 0
    for t, m in E:
        c = [i for i in np.flatnonzero((abs(np.round(n[:, 2]) - m) < .5) & (t - n[:, 0] >= lo) & (t - n[:, 0] <= hi)) if i not in used]
        if c: used.add(c[0]); dl.append(t - n[c[0], 0])
        else: a = n[(n[:, 0] <= t + .02) & (n[:, 1] >= t - .05)]; gh += bool(np.isin(m - np.round(a[:, 2]), [12, 19, 24, 28, 31]).any())
    return len(used), dl, gh
def score(name, ps, hi):
    if not ps: return
    with ThreadPool(4) as p: EV = p.map(lambda q: hear(np.load(q)['x']), ps)
    tp = ne = nn = gh = 0; dl = []
    for E, q in zip(EV, ps):
        n = np.load(q)['n']; n = n[(n[:, 2] >= 27.5) & (n[:, 2] <= 96.4)]; a, b, g = match(E, n, -.02, hi); tp += a; ne += len(E); nn += len(n); dl += b; gh += g
    P, R = tp / max(ne, 1), tp / max(nn, 1); print(f'{name:22s} F {200*P*R/max(P+R,1e-9):5.1f}  right {100*P:5.1f}  found {100*R:5.1f}  overtones {100*gh/max(ne,1):4.1f}  median delay {1000*np.median(dl) if dl else 0:5.1f} ms  ({len(ps)} files)', flush=True)
def files(a, k=1): return sorted(p for p in glob.glob(d + '/*.npz') if os.path.basename(p)[:2] in a and '.amp' not in p)[(int(os.environ.get('OFF', 0)) if k > 1 else 0)::k]
hi = .08 if 'late' in os.environ.get('MODE', '') else .05
t = files(('04', '05'), 5); score('guitar', t, hi); score('guitar, chords', [p for p in t if 'comp' in p], hi); score('guitar, solo', [p for p in t if 'solo' in p], hi)
score("Fortuan's instruments", files(('97',)), hi); print(hear.info.strip())
