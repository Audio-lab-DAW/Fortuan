#!/usr/bin/env python3
"""Draws the practice film of "Music to film" (native/app/res/video/practice.mp4): 16 seconds, four shots, one hit.

The app knows its cuts (4, 8 and 11 s, Scorer::practice) and the tutorial its hit (6.32 s, lessons/film_steps.cpp), so keep
them when it is drawn anew. Everything in it is made here: no picture, sound or font file goes into the repository with it.
    python3 tools/native-app/make_practice_film.py [out.mp4]      needs Pillow, numpy and ffmpeg
"""
import math, os, subprocess, sys, tempfile, wave
import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H, FPS, DUR = 640, 360, 25, 16
CUTS, HIT = (4.0, 8.0, 11.0), 6.32
S = 2  # drawn twice as large, so edges are smooth
rng = np.random.default_rng(421)
STARS = [(rng.random(), rng.random() * .6, .5 + rng.random()) for _ in range(90)]


def sky(top, foot):
    t = np.linspace(0, 1, H * S)[:, None, None]
    a = np.array(top)[None, None] * (1 - t) + np.array(foot)[None, None] * t
    return Image.fromarray(np.broadcast_to(a, (H * S, W * S, 3)).astype(np.uint8).copy())


def glow(im, x, y, r, col, k=1.0):
    q = 4
    y0, x0 = np.mgrid[0:H * S // q, 0:W * S // q]
    d = np.hypot(x0 * q - x * S, y0 * q - y * S) / (r * S)
    g = np.clip(1 - d, 0, 1) ** 2 * k
    layer = Image.fromarray((np.array(col)[None, None] * g[..., None]).clip(0, 255).astype(np.uint8)).resize(im.size, Image.BILINEAR)
    return Image.fromarray(np.minimum(255, np.asarray(im, np.uint16) + np.asarray(layer, np.uint16)).astype(np.uint8))


def dune(d, y, amp, ph, col, shift=0.0):
    pts = [(x * S, (y + amp * math.sin(x / 95 + ph + shift) + amp * .5 * math.sin(x / 41 + ph * 2 + shift)) * S) for x in range(-4, W + 8, 4)]
    d.polygon(pts + [(W * S + 8, H * S), (-8, H * S)], fill=col)


def ease(x):
    x = min(1, max(0, x))
    return x * x * (3 - 2 * x)


NIGHT, DAWN = sky((10, 14, 44), (92, 62, 110)), sky((16, 12, 40), (150, 78, 70))
DARK, BLACK = sky((14, 16, 34), (34, 26, 48)), sky((5, 6, 12), (12, 12, 22))


def shot1(t):  # the moon comes up behind two pyramids
    im = NIGHT.copy()
    d = ImageDraw.Draw(im)
    for x, y, b in STARS:
        v = int(130 * b * (.7 + .3 * math.sin(t * 3 + x * 40)))
        d.ellipse([x * W * S, y * H * S, x * W * S + 3 * b, y * H * S + 3 * b], fill=(v, v, min(255, v + 30)))
    my = 250 - 120 * ease(t / 4.6)
    im = glow(im, 430, my, 150, (120, 110, 90), .8)
    d = ImageDraw.Draw(im)
    d.ellipse([(430 - 36) * S, (my - 36) * S, (430 + 36) * S, (my + 36) * S], fill=(250, 238, 205))
    s = t * 5
    for x, w, h, a, b in ((210 - s, 170, 118, (44, 32, 66), (30, 22, 50)), (390 - s * 1.4, 120, 82, (38, 28, 60), (26, 20, 46))):
        d.polygon([((x - w) * S, 300 * S), (x * S, (300 - h) * S), ((x + w * .25) * S, 300 * S)], fill=a)
        d.polygon([(x * S, (300 - h) * S), ((x + w * .25) * S, 300 * S), ((x + w) * S, 300 * S)], fill=b)
    dune(d, 292, 9, .4, (24, 17, 40), t * .05)
    dune(d, 322, 11, 2.2, (14, 10, 26), t * .09)
    return im


def shot2(t):  # something falls out of the sky and hits the sand
    im = DAWN.copy()
    hit, gx, gy = HIT - 4.0, 250, 286
    shake = 7 * math.exp(-(t - hit) * 5) * math.sin((t - hit) * 70) if t >= hit else 0
    d = ImageDraw.Draw(im)
    for x, y, b in STARS[:50]:
        d.ellipse([x * W * S, y * H * S, x * W * S + 2 * b, y * H * S + 2 * b], fill=(150, 130, 150))
    if t < hit:
        k = ((t + .35) / (hit + .35)) ** 1.7
        x, y = 610 + (gx - 610) * k, -30 + (gy + 30) * k
        for i in range(26):
            f = i / 26
            q = max(0, k - f * .20)
            X, Y = 610 + (gx - 610) * q, -30 + (gy + 30) * q
            r = 8 * (1 - f)
            d.ellipse([(X - r) * S, (Y - r) * S, (X + r) * S, (Y + r) * S], fill=(int(255 - 90 * f), int(210 - 130 * f), int(140 - 70 * f)))
        im = glow(im, x, y, 90, (255, 170, 80), .9)
        d = ImageDraw.Draw(im)
        d.ellipse([(x - 7) * S, (y - 7) * S, (x + 7) * S, (y + 7) * S], fill=(255, 250, 225))
    dune(d, 288 + shake, 8, 1.1, (74, 40, 58))
    if t >= hit:
        a = t - hit
        im = glow(im, gx, gy, 90 + 420 * ease(a / .5), (255, 200, 130), 1.6 * math.exp(-a * 2.6))
        d = ImageDraw.Draw(im, "RGBA")
        for i in range(34):  # sand thrown up
            v, u = 60 + 150 * ((i * 37) % 34) / 34, math.pi * (.08 + .84 * ((i * 13) % 34) / 34)
            X, Y = gx + math.cos(u) * v * a * 1.5, gy - math.sin(u) * v * a * 1.7 + 130 * a * a
            r = 2 + (i % 4)
            if Y < 330:
                d.ellipse([(X - r) * S, (Y - r) * S, (X + r) * S, (Y + r) * S], fill=(230, 160, 110, int(255 * max(0, 1 - a / 1.6))))
        R = 40 + 260 * ease(a / 1.1)
        d.ellipse([(gx - R) * S, (gy - R * .16) * S, (gx + R) * S, (gy + R * .16) * S], outline=(255, 214, 160, int(200 * max(0, 1 - a / 1.1))), width=3 * S)
        for i in range(7):
            r = 16 + 46 * ease(a / 1.6) * (.6 + (i * 5 % 7) / 9)
            X, Y = gx + (i - 3) * 17 * (1 + a * .5), gy - 6 - a * 24 * ((i * 3 % 7) / 7 + .3)
            d.ellipse([(X - r) * S, (Y - r) * S, (X + r) * S, (Y + r * .8) * S], fill=(120, 74, 84, 60))
    d = ImageDraw.Draw(im)
    dune(d, 326 + shake, 9, 2.6, (36, 20, 38))
    if t >= hit and t - hit < .07:
        im = Image.blend(im, Image.new("RGB", im.size, (255, 246, 226)), .75)
    return im


def shot3(t):  # a stone in the sand begins to glow, and its eye opens
    im = DARK.copy()
    k, p = ease(t / 2.2), .75 + .25 * math.sin(t * 5)
    z = 1 + t * .035
    im = glow(im, 320, 190, 230 * z, (40, 170, 190), .85 * k * p)
    d = ImageDraw.Draw(im)
    w, h = 74 * z, 118 * z
    d.rounded_rectangle([(320 - w) * S, (196 - h) * S, (320 + w) * S, (196 + h) * S], 60 * S, fill=(30, 34, 52), outline=(int(60 + 60 * k), int(90 + 140 * k), int(110 + 130 * k)), width=5 * S)
    o = 26 * ease((t - .5) / 1.1) * z
    c = (int(70 + 80 * k), int(110 + 140 * k), int(130 + 120 * k))
    d.arc([(320 - 50 * z) * S, (176 - o) * S, (320 + 50 * z) * S, (176 + o) * S], 0, 360, fill=c, width=4 * S)
    if o > 8:
        r = o * .55
        d.ellipse([(320 - r) * S, (176 - r) * S, (320 + r) * S, (176 + r) * S], fill=c)
        d.ellipse([(320 - r * .4) * S, (176 - r * .4) * S, (320 + r * .4) * S, (176 + r * .4) * S], fill=(16, 20, 34))
    for i in range(3):
        y = 232 + i * 17
        d.line([(320 - 40 * z) * S, y * S, (320 - 40 * z + 80 * z * ease((t - .7 - i * .3) / .8)) * S, y * S], fill=c, width=4 * S)
    dune(d, 304, 8, .9, (18, 14, 28))
    return im


def shot4(t):  # its title
    im = BLACK.copy()
    k = ease(t / 1.2) * (1 - ease((t - 4.1) / .8))
    im = glow(im, 320, 180, 330, (30, 120, 140), .55 * k)
    f = ImageFont.truetype("DejaVuSans-Bold.ttf", 34 * S)
    word, gap = "THE STONE WAKES", (9 + 5 * ease(t / 5)) * S
    ws = [f.getlength(ch) for ch in word]
    x = (W * S - sum(ws) - gap * (len(word) - 1)) / 2
    d = ImageDraw.Draw(im)
    for ch, w in zip(word, ws):
        d.text((x, 158 * S), ch, font=f, fill=tuple(int(12 + (v - 12) * k) for v in (236, 244, 246)))
        x += w + gap
    L = 200 * ease((t - .3) / 1.4)
    d.line([(320 - L) * S, 214 * S, (320 + L) * S, 214 * S], fill=tuple(int(12 + (v - 12) * k) for v in (80, 200, 215)), width=2 * S)
    return im


def sound(path):
    sr, n = 48000, 48000 * DUR
    t = np.arange(n) / sr
    white = rng.standard_normal(n)
    def low(x, hz):  # one pole, twice
        f = np.fft.rfft(x)
        q = np.fft.rfftfreq(len(x), 1 / sr)
        return np.fft.irfft(f / (1 + (q / hz) ** 2), len(x))
    def env(pts):
        return np.interp(t, [p[0] for p in pts], [p[1] for p in pts])
    wind = low(white, 380) * (.7 + .3 * np.sin(t * 1.1)) * env([(0, 0), (1, .5), (4, .6), (8, .3), (11, .1), (13, 0)])
    fall = low(rng.standard_normal(n), 1800) * env([(4, 0), (5, .12), (HIT - .02, .9), (HIT, 0)])
    a = np.clip(t - HIT, 0, None)
    boom = (t >= HIT) * (np.sin(2 * np.pi * (38 * a + 60 * (1 - np.exp(-a * 9)) / 9)) * np.exp(-a * 2.6) * 1.1 + low(rng.standard_normal(n), 900) * np.exp(-a * 5) * 1.6)
    hum = sum(np.sin(2 * np.pi * f * t) / k for k, f in ((1, 110), (2, 165), (3, 220.7), (4, 331))) * env([(8, 0), (9.6, .16), (11, .2), (14.5, .1), (15.8, 0)])
    x = .5 * wind + fall * .7 + boom * .6 + hum
    x = np.tanh(x * .9) * .8
    y = np.stack([x, np.roll(x, 90) * .5 + x * .5], 1)
    with wave.open(path, "wb") as w:
        w.setnchannels(2), w.setsampwidth(2), w.setframerate(sr)
        w.writeframes((y * 32000).clip(-32767, 32767).astype("<i2").tobytes())


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "../../native/app/res/video/practice.mp4")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    wav = os.path.join(tempfile.mkdtemp(), "s.wav")
    sound(wav)
    p = subprocess.Popen(["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-", "-i", wav,
                          "-map_metadata", "-1", "-c:v", "libx264", "-profile:v", "main", "-preset", "veryslow", "-crf", "27", "-g", "50", "-pix_fmt", "yuv420p",
                          "-c:a", "aac", "-b:a", "64k", "-t", str(DUR), "-movflags", "+faststart", out], stdin=subprocess.PIPE)
    for i in range(FPS * DUR):
        t = i / FPS
        k = sum(t >= c - 1e-6 for c in CUTS)
        im = (shot1, shot2, shot3, shot4)[k](t - ((0,) + CUTS)[k])
        p.stdin.write(im.resize((W, H), Image.LANCZOS).tobytes())
    p.stdin.close()
    sys.exit(p.wait())


main()
