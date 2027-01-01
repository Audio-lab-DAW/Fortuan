#!/usr/bin/env python3
"""A made-up loop for the pads (native/app/ctl/song_pads.h): 4 bars at 120, a low and a high sound. made_push_loop.py <folder>"""
import json, math, os, struct, sys

R, BEATS = 44100, 16
BEAT = R // 2


def wav(path, x):
    d = struct.pack("<%df" % len(x), *x)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 1, R, R * 4, 4, 32) + b"data" + struct.pack("<I", len(d)) + d)


def main(out):
    os.makedirs(out, exist_ok=True)
    stems, slices, n = [], [], 0
    for stem, kind, hz, off in (("kick", "kick", 60, 0), ("lead", "lead", 330, BEAT // 2)):
        x = [0.0] * (BEATS * BEAT)
        for b in range(BEATS):
            for k in range(BEAT // 2):
                x[b * BEAT + off + k] = 0.2 * math.sin(2 * math.pi * hz * (1 + b % 4 * 0.25) * k / R) * math.exp(-k / 2500) * min(1, k / 60)
            at = b + off / BEAT
            slices.append({"id": n, "stem": stem, "kind": kind, "from": at, "to": at + 0.5, "note": 40 + b % 4 + (20 if off else 0), "gain": 1, "hold": None})
            n += 1
        wav(os.path.join(out, stem + ".wav"), x)
        stems.append({"id": stem, "file": stem + ".wav"})
    song = {"name": "made", "bpm": 120, "loop": {"samples": BEATS * BEAT, "preSamples": 0, "leadSamples": 0, "sr": R},
            "sections": [{"id": "A", "from": 0, "to": BEATS}], "stems": stems, "slices": slices}
    json.dump(song, open(os.path.join(out, "song.json"), "w"))
    json.dump([], open(os.path.join(out, "variations.json"), "w"))


main(sys.argv[1])
