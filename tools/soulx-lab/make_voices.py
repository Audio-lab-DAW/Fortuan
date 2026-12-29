# The voice samples of fortuan-singer: python make_voices.py <folder with VocalSet's *_row_straight.wav and align.py's .npz> <out folder>
# Each is "Row, row, row your boat, gently down the stream", cut out, played exactly in tune (SoulX sings as far off as its sample is) and
# written with its notes in front. VocalSet (Wilkins, Seetharaman, Wahl, Pardo), CC BY 4.0.
import sys
import librosa
import numpy as np
SRC, OUT = sys.argv[1:3]
WHO = {'mira': 'f5', 'juno': 'f9', 'sol': 'f1', 'teo': 'm9', 'bruno': 'm6', 'ash': 'm4'}  # picked of 19 by measuring a sung test line: clean and light, most air, strongest ring, high, darkest, roughest
if len(sys.argv) > 3: WHO = {w: w for w in sys.argv[3].split(',')}  # singers of VocalSet to try
W = ['R-OW1'] * 3 + ['Y-AO1-R', 'B-OW1-T', 'JH-EH1-N-T-L-IY0', 'JH-EH1-N-T-L-IY0', 'D-AW1-N', 'DH-AH0', 'S-T-R-IY1-M']
T = [2, 2, 2, 2, 2, 2, 3, 2, 2, 2]
P = [0, 0, 0, 2, 4, 4, 2, 4, 5, 7]
SR = 24000
for name, who in WHO.items():
    y, _ = librosa.load(f'{SRC}/{who}_row_straight.wav', sr=SR)
    y, _ = librosa.effects.trim(y, top_db=35)
    z = np.load(f'{SRC}/{who}_row_straight.wav.npz')
    L, ton = [int(x) for x in z['L']], int(z['ton'])
    y = y[:(L[-1] + 6) * 480]
    f, v, _ = librosa.pyin(y, fmin=70, fmax=900, sr=SR, hop_length=480, frame_length=2048)
    m = librosa.hz_to_midi(np.where(np.isnan(f), 1, f))
    off = [m[a + 3:b - 2][v[a + 3:b - 2]] - ton - p for a, b, p in zip(L, L[1:], P)]
    st = float(np.median(np.concatenate(off)))  # how far off it is, in semitones
    r = 2 ** (st / 12)                          # played slower by this it is in tune
    n = int(len(y) * r)
    y = librosa.resample(y, orig_sr=SR * 4, target_sr=int(round(SR * 4 * r)), res_type='fft')[:n]
    y = y / np.abs(y).max() * .7
    d = ([L[0] * .02 * r] if L[0] else []) + [(b - a) * .02 * r for a, b in zip(L, L[1:])] + [.12 * r]
    rows = ([(d[0], '-', 0, 1)] if L[0] else []) + [(s, w, ton + p, t) for s, w, p, t in zip(d[1 if L[0] else 0:], W, P, T)] + [(d[-1], '-', 0, 1)]
    head = ' '.join([str(len(rows))] + ['%.4f %s %d %d' % x for x in rows]) + '\n'
    with open(f'{OUT}/{name}.voice', 'wb') as o:
        o.write(head.encode()); o.write(np.round(y * 32767).astype('<i2').tobytes())
    print(name, who, 'was %+.0f cents off, %.1f s' % (st * 100, len(y) / SR))
