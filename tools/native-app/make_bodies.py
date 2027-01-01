#!/usr/bin/env python3
"""The Sun, the planets, the Moon and the rocks that Gaia shows (native/app/devices/gaia_bodies.cpp): native/app/res/bodies/.

  python3 tools/native-app/make_bodies.py SOURCES     SOURCES: a folder with the files named in MAPS, as downloaded

Where they come from (NOTICE.md):
  Solar System Scope, https://www.solarsystemscope.com/textures/ (2k_*.jpg, 2k_saturn_ring_alpha.png), CC BY 4.0, made from NASA's
  maps. Changed here: made smaller; Mars and Neptune brought to the colours the eye would see (Neptune: Irwin and others,
  MNRAS 527, 2024: nearly as pale as Uranus).
  NASA's Scientific Visualization Studio, CGI Moon Kit, https://svs.gsfc.nasa.gov/4720 (lroc_color_2k.jpg, ldem_3_8bit.jpg), public domain.
  NASA/JHUAPL/SwRI, New Horizons, https://photojournal.jpl.nasa.gov/catalog/PIA20291 (plhemi.jpg), public domain: Pluto's one side as seen
  on 13 July 2015. The rest was seen from afar only or, in the south, not at all: it gets the plain colour of its latitude.
  NASA 3D Resources, 1999 RQ36 (Bennu), https://science.nasa.gov/3d-resources/1999-rq36-asteroid/ (bennu.glb), public domain.
Oumuamua is worked out here: no picture shows more than a dot. Its light changed as that of a long body or a flat disc turning end
over end does (1:8 or 1:6, Mashchenko, arXiv 1906.03696), and it was dark and reddish. This is the long one.

A rock is a grid of W x H points: uint16 W, H, then for each int16 x, y, z (32767 = 1) and uint8 r, g, b, 0. The long way round first."""
import json, os, struct, sys
import numpy as np
from PIL import Image, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'app', 'res', 'bodies')
MAPS = {'earth': '2k_earth_daymap.jpg', 'night': '2k_earth_nightmap.jpg', 'clouds': '2k_earth_clouds.jpg', 'sun': '2k_sun.jpg', 'mercury': '2k_mercury.jpg',
        'venus': '2k_venus_atmosphere.jpg', 'mars': '2k_mars.jpg', 'jupiter': '2k_jupiter.jpg', 'saturn': '2k_saturn.jpg', 'uranus': '2k_uranus.jpg',
        'neptune': '2k_neptune.jpg', 'moon': 'moon2k.jpg', 'moonh': 'ldem.jpg'}
GREY = ('clouds', 'moonh')


def grey_part(a, keep):
    g = a @ np.array([.3, .59, .11])
    return g[..., None] + (a - g[..., None]) * keep


def maps(src):
    for name, f in MAPS.items():
        im = Image.open(os.path.join(src, f)).convert('L' if name in GREY else 'RGB').resize((1024, 512), Image.LANCZOS)
        a = np.asarray(im, float)
        if name == 'mars': a = grey_part(a, .62) * np.array([.98, 1.02, 1.0]) * 1.06
        if name == 'neptune': a = grey_part(a, .42) * np.array([1.0, 1.16, 1.05]) * 1.25 + np.array([18, 30, 26])
        if name == 'uranus': a = grey_part(a, .8)
        if name == 'moonh': im = im.filter(ImageFilter.GaussianBlur(.7)); a = np.asarray(im, float)
        Image.fromarray(np.clip(a, 0, 255).astype('uint8')).save(os.path.join(OUT, name + '.jpg'), quality=86, optimize=True, subsampling=0 if name in ('jupiter', 'mars') else 2)
    ring = np.asarray(Image.open(os.path.join(src, '2k_saturn_ring_alpha.png')).convert('RGBA').resize((512, 1), Image.LANCZOS))
    Image.fromarray(ring).save(os.path.join(OUT, 'rings.png'), optimize=True)


def pluto(src, cx=.5055, cy=.4865, r=.2985, lat0=43):
    """the photo laid back on the ball, its middle at longitude 0"""
    a = np.asarray(Image.open(os.path.join(src, 'plhemi.jpg')).convert('RGB').filter(ImageFilter.GaussianBlur(.6)), float); n = a.shape[0]
    lon = ((np.arange(1024) + .5) / 1024 - .5) * 2 * np.pi; lat = (.5 - (np.arange(512) + .5) / 512) * np.pi; lo, la = np.meshgrid(lon, lat); t = np.radians(lat0)
    x = np.cos(la) * np.sin(lo); y = np.cos(t) * np.sin(la) - np.sin(t) * np.cos(la) * np.cos(lo); z = np.sin(t) * np.sin(la) + np.cos(t) * np.cos(la) * np.cos(lo)
    px = np.clip((cx + x * r) * n - .5, 0, n - 2); py = np.clip((cy - y * r) * n - .5, 0, n - 2); i, j = px.astype(int), py.astype(int); fx, fy = (px - i)[..., None], (py - j)[..., None]
    c = (a[j, i] * (1 - fx) + a[j, i + 1] * fx) * (1 - fy) + (a[j + 1, i] * (1 - fx) + a[j + 1, i + 1] * fx) * fy
    c /= np.maximum(.35, z)[..., None] ** .22; seen = np.clip((z - .2) / .3, 0, 1); seen = (seen * seen * (3 - 2 * seen))[..., None]
    row = (c * seen).sum(1) / np.maximum(1e-3, seen.sum(1)); known = seen.sum(1)[:, 0] > 20; k = np.where(known)[0]; row[k[-1] + 1:] = row[k[-1] - 12:k[-1] + 1].mean(0)
    row = np.stack([np.convolve(np.pad(row[:, q], 20, 'edge'), np.ones(41) / 41, 'valid') for q in range(3)], 1)
    p = np.stack([np.cos(la) * np.cos(lo), np.sin(la), np.cos(la) * np.sin(lo)], -1).reshape(-1, 3); far = row[:, None] * (1 + .16 * noise(p, 41, 4, 2.2).reshape(512, 1024))[..., None]
    Image.fromarray(np.clip(c * seen + far * (1 - seen), 0, 255).astype('uint8')).save(os.path.join(OUT, 'pluto.jpg'), quality=86, optimize=True)


def noise(p, seed, octaves, first):
    """smooth noise on points, -1 .. 1"""
    rng = np.random.default_rng(seed); out = np.zeros(len(p)); amp, total = 1.0, 0.0
    for o in range(octaves):
        q = p * first * 2 ** o + rng.uniform(0, 50, 3); i = np.floor(q).astype(int); f = q - i; f = f * f * (3 - 2 * f)
        h = np.zeros(len(p))
        for c in range(8):
            d = np.array([c & 1, c >> 1 & 1, c >> 2 & 1]); n = i + d
            v = np.sin((n * np.array([127.1, 311.7, 74.7])).sum(1) + seed * 13.7 + o) * 43758.5453
            h += (v - np.floor(v)) * np.prod(np.where(d, f, 1 - f), axis=1)
        out += amp * (2 * h - 1); total += amp; amp *= .52
    return out / total


def pits(p, seed, n, lo, hi):
    """craters: how far down each point lies"""
    rng = np.random.default_rng(seed); out = np.zeros(len(p))
    for _ in range(n):
        c = p[rng.integers(len(p))]; r = lo * (hi / lo) ** rng.uniform(0, 1) ** 2; d = np.linalg.norm(p - c, axis=1) / r
        out += r * (np.where(d < 1, -.22 * (1 - d * d), 0) + .05 * np.exp(-((d - 1.05) / .18) ** 2))
    return out


def write(name, p, col, w, h):
    p = p / np.linalg.norm(p, axis=1).max()
    a = np.zeros(len(p), dtype=[('p', '<i2', 3), ('c', 'u1', 4)]); a['p'] = np.round(p * 32767); a['c'][:, :3] = np.clip(col, 0, 255)
    open(os.path.join(OUT, name + '.rock'), 'wb').write(struct.pack('<HH', w, h) + a.tobytes())


def grid(w, h):
    lon = np.arange(w) / w * 2 * np.pi; lat = (np.arange(h) / (h - 1) - .5) * np.pi
    lo, la = np.meshgrid(lon, lat); lo, la = lo.ravel(), la.ravel()
    return np.stack([np.cos(la) * np.cos(lo), np.sin(la), np.cos(la) * np.sin(lo)], 1)


def bennu(src, w=192, h=96):
    b = open(os.path.join(src, 'bennu.glb'), 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + n]); body = b[28 + n:]
    v = np.frombuffer(body, '<f4', j['accessors'][0]['count'] * 3, j['bufferViews'][0]['byteOffset']).reshape(-1, 3).astype(float); v -= v.mean(0)
    r = np.linalg.norm(v, axis=1); u = v / r[:, None]; g = grid(w, h); out = np.zeros(len(g))
    # its own axis of turning is where it is shortest: that is y in the file already or not
    k = np.argmin([np.ptp(v[:, i]) for i in range(3)]); order = [(k + 1) % 3, k, (k + 2) % 3]; u = u[:, order]
    for i in range(0, len(g), 512):
        d = g[i:i + 512] @ u.T; near = np.argpartition(-d, 6, axis=1)[:, :6]; m = np.take_along_axis(d, near, 1); wt = np.exp((m - m.max(1, keepdims=True)) * 3000) + 1e-9
        out[i:i + 512] = (r[near] * wt).sum(1) / wt.sum(1)
    out /= out.max(); rough = noise(g, 3, 3, 14)   # its boulders: the model from Earth's radar has none
    p = g * (out * (1 + .012 * rough + .02 * np.maximum(0, noise(g, 9, 2, 24) - .35)))[:, None]
    tone = 92 * (1 + .22 * noise(g, 5, 4, 5) + .3 * np.maximum(0, noise(g, 8, 2, 22) - .4))
    write('bennu', p, tone[:, None] * np.array([1.0, .985, .97]), w, h)


def oumuamua(w=128, h=224):
    # points along the long way, x; round it, w of them
    t = (np.arange(h) / (h - 1)) * np.pi; a = np.arange(w) / w * 2 * np.pi; A, T = np.meshgrid(a, t); A, T = A.ravel(), T.ravel()
    x = -np.cos(T); thick = np.sin(T) ** .72 * .142
    q = np.stack([x, thick * np.cos(A) * 1.12, thick * np.sin(A) * .86], 1); s = q * np.array([1, 2.2, 2.2])
    swell = 1 + .28 * noise(s, 21, 2, 2.1) + .15 * noise(s, 22, 4, 5) + .05 * noise(s, 27, 3, 22)
    q[:, 1:] *= swell[:, None]; q[:, 1] += .02 * np.sin(2.4 * x + .6); q[:, 2] += .013 * np.sin(3.3 * x)
    out = np.stack([np.zeros(len(q)), np.cos(A), np.sin(A)], 1); q += out * (pits(q, 5, 260, .012, .11) * np.minimum(1, np.sin(T) * 4))[:, None]
    n = noise(s, 31, 4, 4); iron = np.clip(.5 + 1.1 * noise(s, 33, 3, 3), 0, 1)[:, None]
    col = (np.array([92, 78, 72]) * (1 - iron) + np.array([134, 78, 56]) * iron) * (1 + .3 * n)[:, None]
    write('oumua', q, col, w, h)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); maps(sys.argv[1]); pluto(sys.argv[1]); bennu(sys.argv[1]); oumuamua()
    print(sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT)) // 1024, 'kB in', len(os.listdir(OUT)), 'files')
