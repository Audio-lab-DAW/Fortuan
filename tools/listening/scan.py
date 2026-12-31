#!/usr/bin/env python3
"""Fortuan listening scan: measures every audio file, reads only, resumable.

  python3 scan.py ROOT OUTDIR [--jobs N] [--watch MIN] [--ffmpeg PATH]

ROOT is the drive. Results go to OUTDIR/results.jsonl (one line a file) and
OUTDIR/progress.json. Nothing under ROOT is changed except OUTDIR.
rights, by the folder in ROOT/Ilja's Picks: "Ilja's Music" = "mine" (may train), "Suno and ChatGPT" and
"Music I Like" = "study" (never train). A file in "Ilja's Music" that carries a Suno or ChatGPT mark (name, tags,
download source) is "ask": not trained until Ilja says. Elsewhere: "ask" for project folders, else "study".
A file from Ilja's Picks is moved, once measured, to Ilja's Picks/Scanned/<its folder>/ (its Song.txt with it), so Ilja
sees what is done and may delete it. Nothing is ever deleted or overwritten here, and files elsewhere are never moved.
mine.txt beside this script adds files or folders (ending /) Ilja has said are their own.
"""
import argparse, json, os, re, subprocess, sys, time
from concurrent.futures import ProcessPoolExecutor, FIRST_COMPLETED, wait
import numpy as np

EXT = {'.wav', '.mp3', '.flac', '.aif', '.aiff', '.m4a', '.ogg', '.aac', '.opus', '.wma'}
SR = 44100
MAX_S = 600            # a longer file is measured on its first ten minutes
FIRST = ["Ilja's Picks", 'Music', 'Downloads', 'Cubase Projects', 'Bitwig Projects']
ASK = ('Cubase Projects/', 'Bitwig Projects/')
PICKS = "Ilja's Picks/"
SCANNED = PICKS + 'Scanned/'
SETTLE = 120            # seconds a dropped file must lie still (a copy may still be running)
OWN = PICKS + "Ilja's Music/"
AI_MARK = re.compile(r'suno|chatgpt|openai|udio\.com|(?<![a-z])udio(?![a-z])')
MINE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mine.txt')
NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
MAJ = np.array([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88])
MIN = np.array([6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])
BANDS = [('sub', 20, 60), ('bass', 60, 200), ('lowmid', 200, 800), ('mid', 800, 3000),
         ('high', 3000, 8000), ('air', 8000, 20000)]


def rights(rel):
    low = rel.lower()
    own = rel.startswith(OWN)
    if AI_MARK.search(os.path.basename(low) if own else low):
        return 'ask' if own else 'study'
    if own:
        return 'mine'
    if os.path.exists(MINE):               # one path a line, relative to ROOT; a folder ends with /
        for line in open(MINE, encoding='utf-8'):
            m = line.strip()
            if m and (rel == m or (m.endswith('/') and rel.startswith(m))):
                return 'mine'
    if rel.startswith(ASK):
        return 'ask'
    return 'study'


def db(x):
    return round(float(20 * np.log10(max(x, 1e-9))), 2)


def where_from(path):
    """macOS notes where a download came from; '' elsewhere or when there is no note."""
    if sys.platform != 'darwin':
        return ''
    p = subprocess.run(['xattr', '-px', 'com.apple.metadata:kMDItemWhereFroms', path], capture_output=True, text=True)
    try:
        return bytes.fromhex(''.join(p.stdout.split())).decode('latin-1').lower()
    except ValueError:
        return ''


def measure(path, ffmpeg):
    p = subprocess.run([ffmpeg, '-hide_banner', '-nostats', '-nostdin', '-threads', '1', '-t', str(MAX_S),
                        '-i', path, '-map', '0:a:0', '-af', 'ebur128=peak=true:framelog=verbose',
                        '-ac', '2', '-ar', str(SR), '-f', 'f32le', '-'],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=900)
    a = np.frombuffer(p.stdout, dtype=np.float32)
    if a.size < 2:
        raise ValueError('no audio')
    a = np.nan_to_num(a[:a.size // 2 * 2].reshape(-1, 2))
    log = p.stderr.decode('utf-8', 'replace')
    out = {}
    head = log[:log.find('Output #0')] if 'Output #0' in log else log     # the file's own tags
    tags = '\n'.join(x for x in head.splitlines() if not x.startswith(('Input #', '[')))  # not its path
    if AI_MARK.search(tags.lower()) or AI_MARK.search(where_from(path)):
        out['ai_mark'] = True
    tail = log[log.rfind('Summary:'):] if 'Summary:' in log else ''
    for key, pat in (('lufs', r'I:\s+(-?[\d.]+) LUFS'), ('lra', r'LRA:\s+(-?[\d.]+) LU'),
                     ('truepeak', r'Peak:\s+(-?[\d.]+) dBFS')):
        m = re.search(pat, tail)
        if m:
            out[key] = float(m.group(1))
    mid = (a[:, 0] + a[:, 1]) * 0.5
    side = (a[:, 0] - a[:, 1]) * 0.5
    out['seconds'] = round(len(mid) / SR, 3)
    peak = float(np.abs(a).max())
    rms = float(np.sqrt(np.mean(mid ** 2)))
    out.update(peak=db(peak), rms=db(rms), crest=round(db(peak) - db(rms), 2),
               clipped=int(np.count_nonzero(np.abs(a) >= 0.999)))

    n, hop = 4096, 1024
    if len(mid) < n:
        mid = np.pad(mid, (0, n - len(mid)))
        side = np.pad(side, (0, n - len(side)))
    win = np.hanning(n).astype(np.float32)
    f = np.fft.rfftfreq(n, 1 / SR)
    masks = [(name, (f >= lo) & (f < hi)) for name, lo, hi in BANDS]
    pow_m = np.zeros(len(f))
    pow_s = np.zeros(len(f))
    flux, prev = [], None
    starts = np.arange(0, len(mid) - n + 1, hop)
    for i in range(0, len(starts), 256):            # blocks keep memory small
        idx = starts[i:i + 256][:, None] + np.arange(n)
        M = np.abs(np.fft.rfft(mid[idx] * win, axis=1))
        S = np.abs(np.fft.rfft(side[idx] * win, axis=1))
        pow_m += (M ** 2).sum(0)
        pow_s += (S ** 2).sum(0)
        L = np.log1p(M)
        first = L[:1] if prev is None else prev
        flux.append(np.maximum(np.diff(np.vstack([first, L]), axis=0), 0).sum(1))
        prev = L[-1:]
    total = pow_m.sum() + 1e-12
    out['bands'] = {name: round(float(10 * np.log10(pow_m[m].sum() / total + 1e-9)), 2) for name, m in masks}
    out['width'] = {name: round(float(pow_s[m].sum() / (pow_m[m].sum() + pow_s[m].sum() + 1e-12)), 3)
                    for name, m in masks}
    out['centroid'] = round(float((f * pow_m).sum() / total))

    env = np.concatenate(flux)
    env = env - env.mean()
    fps = SR / hop
    if out['seconds'] >= 3 and env.std() > 0:
        N = 1 << int(np.ceil(np.log2(len(env) * 2)))
        ac = np.fft.irfft(np.abs(np.fft.rfft(env, N)) ** 2)[:len(env)]
        ac /= ac[0]
        lags = np.arange(int(fps * 60 / 200), min(int(fps * 60 / 60) + 1, len(ac) // 2))
        if len(lags) > 3:
            bpm = 60 * fps / lags
            # multiples of the beat count too; a mild preference around 125
            score = np.array([ac[l] + 0.5 * ac[min(2 * l, len(ac) - 1)] + 0.25 * ac[min(4 * l, len(ac) - 1)] for l in lags])
            score *= np.exp(-0.5 * (np.log2(bpm / 125) / 0.9) ** 2)
            k = int(np.argmax(score))
            frac = 0.0
            if 0 < k < len(lags) - 1:
                d = score[k - 1] - 2 * score[k] + score[k + 1]
                frac = float(0.5 * (score[k - 1] - score[k + 1]) / d) if d else 0.0
            out['bpm'] = round(float(60 * fps / (lags[k] + frac)), 2)
            out['beat_strength'] = round(float(ac[lags[k]]), 3)
        sel = (f > 55) & (f < 5000)
        pc = np.round(12 * np.log2(f[sel] / 440) + 69).astype(int) % 12
        chroma = np.array([np.sqrt(pow_m[sel][pc == i]).sum() for i in range(12)])
        if chroma.std() > 0:
            sc = [(np.corrcoef(chroma, np.roll(prof, r))[0, 1], NOTES[r] + q)
                  for prof, q in ((MAJ, ''), (MIN, 'm')) for r in range(12)]
            sc.sort(reverse=True)
            out['key'] = sc[0][1]
            out['key_margin'] = round(float(sc[0][0] - sc[1][0]), 3)
    if out['seconds'] >= 30:                        # shape of the song, one value a second
        s = len(mid) // SR
        e = np.sqrt((mid[:s * SR].reshape(s, SR) ** 2).mean(1))
        out['curve'] = [round(db(v), 1) for v in e]
    return out


def one(args):
    root, rel, size, mtime, ffmpeg = args
    rec = {'path': rel, 'size': size, 'mtime': mtime, 'rights': rights(rel)}
    try:
        rec.update(measure(os.path.join(root, rel), ffmpeg))
    except Exception as e:
        rec['error'] = f'{type(e).__name__}: {e}'[:200]
    if rec['rights'] == 'mine' and (rec.get('ai_mark') or 'error' in rec):
        rec['rights'] = 'ask'
    return rec


def find(root, out):
    files = []
    skip = os.path.realpath(out)
    for d, dirs, names in os.walk(root):
        dirs[:] = [x for x in dirs if not x.startswith('.') and os.path.realpath(os.path.join(d, x)) != skip]
        for nm in names:
            if nm.startswith('.') or os.path.splitext(nm)[1].lower() not in EXT:
                continue
            p = os.path.join(d, nm)
            try:
                st = os.stat(p)
            except OSError:
                continue
            rel = os.path.relpath(p, root)
            if rel.startswith(SCANNED):
                continue
            if rel.startswith(PICKS) and time.time() - st.st_ctime < SETTLE:
                continue                                  # still being copied: the next look takes it
            files.append((os.path.relpath(p, root), st.st_size, int(st.st_mtime)))

    def order(f):
        top = f[0].split(os.sep)[0]
        return (FIRST.index(top) if top in FIRST else len(FIRST), f[0])
    return sorted(files, key=order)


def free_name(path):
    base, ext = os.path.splitext(path)
    n, out = 2, path
    while os.path.exists(out) or os.path.exists(os.path.splitext(out)[0] + '.txt'):
        out, n = f'{base} {n}{ext}', n + 1
    return out


def file_away(root, rec):
    """Moves a measured file of Ilja's Picks under Scanned and says where it lies now. A file that failed stays."""
    rel = rec['path']
    if not rel.startswith(PICKS) or 'error' in rec:
        return
    inner = rel[len(PICKS):]
    src = os.path.join(root, rel)
    dst = free_name(os.path.join(root, SCANNED, inner if os.sep in inner else os.path.join('Unsorted', inner)))
    try:
        st = os.stat(src)
        if (st.st_size, int(st.st_mtime)) != (rec['size'], rec['mtime']):
            return                                        # changed while it was measured: measured again next time
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        os.rename(src, dst)
    except OSError:
        return
    txt = os.path.splitext(src)[0] + '.txt'
    if os.path.isfile(txt):
        try:
            os.rename(txt, os.path.splitext(dst)[0] + '.txt')
        except OSError:
            pass
    rec['from'], rec['path'] = rel, os.path.relpath(dst, root)


def profile(out, res):
    """Ilja's sound, from the files that are their own (rights "mine"), copies counted once. Rebuilt after every run."""
    songs = {}
    if os.path.exists(res):
        for line in open(res, encoding='utf-8'):
            try:
                r = json.loads(line)
            except ValueError:
                continue
            if r.get('rights') == 'mine' and 'error' not in r:
                songs[(r.get('size'), r.get('seconds'), r.get('lufs'))] = r
    songs = list(songs.values())

    def spread(get):
        v = [x for x in map(get, songs) if x is not None]
        return None if not v else {k: round(float(np.percentile(v, q)), 2) for k, q in (('low', 10), ('mid', 50), ('high', 90))}
    keys = {}
    for r in songs:
        if 'key' in r:
            keys[r['key']] = keys.get(r['key'], 0) + 1
    p = {'songs': len(songs), 'minutes': round(sum(r.get('seconds', 0) for r in songs) / 60, 1),
         'keys': dict(sorted(keys.items(), key=lambda k: -k[1]))}
    for name in ('bpm', 'lufs', 'lra', 'crest', 'centroid', 'seconds'):
        p[name] = spread(lambda r: r.get(name))
    for name in ('bands', 'width'):
        p[name] = {b: spread(lambda r: r.get(name, {}).get(b)) for b, _, _ in BANDS}
    with open(os.path.join(out, 'profile.json'), 'w', encoding='utf-8') as fh:
        json.dump(p, fh, indent=1)


def collect_notes(root, out):
    """Ilja's own words: Song.txt beside Song.mp3 in Ilja's Picks (Scanned too), gathered into notes.json each run."""
    notes = {}
    for d, _, names in os.walk(os.path.join(root, PICKS)):
        for nm in names:
            stem, ext = os.path.splitext(nm)
            if ext.lower() not in EXT or stem + '.txt' not in names:
                continue
            with open(os.path.join(d, stem + '.txt'), encoding='utf-8', errors='replace') as fh:
                notes[os.path.relpath(os.path.join(d, nm), root)] = fh.read(4000).strip()
    with open(os.path.join(out, 'notes.json'), 'w', encoding='utf-8') as fh:
        json.dump(notes, fh, ensure_ascii=False, indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('root')
    ap.add_argument('out')
    ap.add_argument('--jobs', type=int, default=2)
    ap.add_argument('--watch', type=int, default=0, help='minutes between looks for new files; 0 = stop when done')
    ap.add_argument('--ffmpeg', default='ffmpeg')
    ap.add_argument('--limit', type=int, default=0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    res = os.path.join(a.out, 'results.jsonl')
    lock = os.path.join(a.out, 'scan.pid')
    if os.path.exists(lock):
        try:
            os.kill(int(open(lock).read()), 0)
            sys.exit('already running')
        except (ValueError, OSError):
            pass
    open(lock, 'w').write(str(os.getpid()))
    while True:
        done = set()
        if os.path.exists(res):
            for line in open(res, encoding='utf-8'):
                try:
                    r = json.loads(line)
                    done.add((r['path'], r['size'], r['mtime']))
                except (ValueError, KeyError):
                    pass
        files = find(a.root, a.out)
        todo = [f for f in files if f not in done]
        collect_notes(a.root, a.out)
        have, errors, started = len(files) - len(todo), 0, time.time()   # count before --limit cuts
        if a.limit:
            todo = todo[:a.limit]

        def progress(n):
            json.dump({'found': len(files), 'done': have + n, 'errors_this_run': errors,
                       'per_minute': round(n / max(time.time() - started, 1) * 60, 1),
                       'at': time.strftime('%Y-%m-%dT%H:%M:%S%z')},
                      open(os.path.join(a.out, 'progress.json'), 'w'))
        progress(0)
        if os.path.exists(res) and os.path.getsize(res):     # a run ended mid-line: start on a fresh one
            with open(res, 'rb+') as fh:
                fh.seek(-1, os.SEEK_END)
                if fh.read(1) != b'\n':
                    fh.write(b'\n')
        with ProcessPoolExecutor(a.jobs) as ex, open(res, 'a', encoding='utf-8') as fh:
            it = iter([(a.root, *f, a.ffmpeg) for f in todo])
            running, n = set(), 0
            while True:
                while len(running) < a.jobs * 2:
                    job = next(it, None)
                    if job is None:
                        break
                    running.add(ex.submit(one, job))
                if not running:
                    break
                ready, running = wait(running, return_when=FIRST_COMPLETED)
                for fut in ready:
                    rec = fut.result()
                    errors += 'error' in rec
                    file_away(a.root, rec)
                    fh.write(json.dumps(rec) + '\n')
                    n += 1
                fh.flush()
                if n % 25 < len(ready):
                    progress(n)
            progress(n)
        collect_notes(a.root, a.out)                  # again: files have moved
        profile(a.out, res)
        if not a.watch:
            break
        time.sleep(a.watch * 60)
    os.remove(lock)


if __name__ == '__main__':
    main()
