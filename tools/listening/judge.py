#!/usr/bin/env python3
"""The first "sounds like you" judge: learned from Ilja's own songs only (no other music teaches it).

  python3 -I judge.py train  MODEL.onnx JUDGE.json SONG...
  python3 -I judge.py score  MODEL.onnx JUDGE.json SONG...

MODEL = CLAP audio_model_quantized.onnx (Apache-2.0, the one Search by sound uses). Every 10 s piece of a song is
turned into CLAP's 512 numbers; a song is the mean of its pieces. The judge keeps the songs' numbers; a new piece of
music scores as its mean likeness to the three nearest of them. Names with "udio", "suno" or "chatgpt" are refused.
"""
import json, os, re, subprocess, sys
import numpy as np
import onnxruntime as ort

SR, N, AI = 48000, 480000, re.compile(r'suno|chatgpt|openai|(?<![a-z])udio(?![a-z])', re.I)


def mel(fmin=50, fmax=14000, n=64, nfft=1024):
    f = np.fft.rfftfreq(nfft, 1 / SR)
    m = lambda x: np.where(x < 1000, x / (200 / 3), 15 + np.log(np.maximum(x, 1) / 1000) / (np.log(6.4) / 27))
    im = lambda x: np.where(x < 15, x * 200 / 3, 1000 * np.exp((np.log(6.4) / 27) * (x - 15)))
    p = im(np.linspace(m(np.array(fmin)), m(np.array(fmax)), n + 2))
    t = np.maximum(0, np.minimum((f[None] - p[:-2, None]) / (p[1:-1] - p[:-2])[:, None],
                                 (p[2:, None] - f[None]) / (p[2:] - p[1:-1])[:, None]))
    return t * (2 / (p[2:] - p[:-2]))[:, None]


MEL, WIN = mel(), np.hanning(1025)[:-1]


def features(x):
    x = np.pad(np.tile(x, max(1, N // len(x)))[:N], (0, max(0, N - len(x) * max(1, N // len(x)))))
    x = np.pad(x, 512, mode='reflect')
    frames = np.lib.stride_tricks.sliding_window_view(x, 1024)[::480] * WIN
    return (10 * np.log10(np.maximum((np.abs(np.fft.rfft(frames)) ** 2) @ MEL.T, 1e-10))).astype(np.float32)


def embed(session, path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-t', '600', '-i', path, '-ac', '1', '-ar', str(SR),
                          '-f', 'f32le', '-'], stdout=subprocess.PIPE, check=True).stdout
    x = np.frombuffer(raw, dtype=np.float32)
    pieces = [x[i:i + N] for i in range(0, max(1, len(x) - N // 2), N)]
    pieces = [p for p in pieces if len(p) and np.sqrt(np.mean(p ** 2)) > 1e-3]
    name = session.get_inputs()[0].name
    v = np.concatenate([session.run(None, {name: features(p)[None, None]})[0] for p in pieces])
    v /= np.linalg.norm(v, axis=1, keepdims=True)
    v = v.mean(0)
    return v / np.linalg.norm(v)


def like(v, songs):
    return float(np.sort(songs @ v)[-3:].mean())


def main():
    what, model, judge, files = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    session = ort.InferenceSession(model, providers=['CPUExecutionProvider'])
    if what == 'train':
        names, vecs = [], []
        for f in files:
            if AI.search(os.path.basename(f)):
                continue
            v = embed(session, f)
            if not vecs or max(float(v @ u) for u in vecs) < 0.999:      # a copy counts once
                names.append(os.path.basename(f))
                vecs.append(v)
        V = np.stack(vecs)
        own = [like(V[i], np.delete(V, i, 0)) for i in range(len(V))]    # each song against the others
        out = {'songs': names, 'vectors': np.round(V, 5).tolist(),
               'own': [round(float(np.percentile(own, q)), 3) for q in (10, 50, 90)]}
        json.dump(out, open(judge, 'w'))
        print(len(V), 'songs; each against the others: 10/50/90 %', out['own'])
    else:
        j = json.load(open(judge))
        V = np.array(j['vectors'])
        for f in files:
            print(round(like(embed(session, f), V), 3), os.path.basename(f))


if __name__ == '__main__':
    main()
