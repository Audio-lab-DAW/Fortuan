#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
# SPDX-License-Identifier: GPL-3.0-or-later
# Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
"""Find one persistent sound edit in 64 mixer scenes with six offline renders.

Run with: python3 tools/native-lab/sound_history_check.py build/albus
"""

import json
import math
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


VERSIONS = 64
PLANTED = 46
RENDER_LIMIT = 6
RATE = 48000
FRAMES = RATE // 2


def reference_mix():
    # The original mix is already bounced to one stereo track at unity gain.
    # Keep those samples as the reference so obtaining it costs no search render.
    samples = []
    for frame in range(FRAMES):
        time = frame / RATE
        envelope = 0.25 * math.sin(math.pi * frame / FRAMES) ** 2
        samples.extend((envelope * math.sin(math.tau * 220 * time),
                        envelope * math.sin(math.tau * 330 * time)))
    pcm = struct.pack(f"<{len(samples)}f", *samples)
    header = struct.pack("<4sI8sIHHIIHH4sI", b"RIFF", 36 + len(pcm), b"WAVEfmt ",
                         16, 3, 2, RATE, RATE * 8, 8, 32, b"data", len(pcm))
    return header + pcm


def write_history(directory):
    for version in range(1, VERSIONS + 1):
        volume = 0.5 if version >= PLANTED else 1
        scene = {"sr": RATE, "frames": FRAMES, "quantum": 128, "master": 1,
                 "nodes": [{"id": "mix", "name": f"Mix {version}", "kind": "audio",
                            "in": "reference.wav", "vol": volume, "pan": 0}],
                 "inputs": {"@master": [{"from": "mix"}]}}
        (directory / f"version-{version}.json").write_text(json.dumps(scene), encoding="utf-8")


def first_changed(versions, differs):
    # Version 1 is the cached reference. versions + 1 means no sound change.
    low, high = 2, versions + 1
    while low < high:
        mid = (low + high) // 2
        if differs(mid):
            high = mid
        else:
            low = mid + 1
    return low if low <= versions else None


def measure(albus, directory):
    reference = reference_mix()
    (directory / "reference.wav").write_bytes(reference)
    write_history(directory)
    expected = struct.unpack_from(f"<{FRAMES * 2}f", reference, 44)
    probes = []

    def differs(version):
        probes.append(version)
        wav = directory / f"probe-{version}.wav"
        subprocess.run([albus, directory / f"version-{version}.json", wav], check=True,
                       stdout=subprocess.DEVNULL, timeout=30)
        rendered = wav.read_bytes()
        if len(rendered) != len(reference) or rendered[:44] != reference[:44]:
            raise ValueError(f"version {version} returned an unexpected WAV format or length")
        actual = struct.unpack_from(f"<{FRAMES * 2}f", rendered, 44)
        if not all(math.isfinite(sample) for sample in actual) or not any(actual):
            raise ValueError(f"version {version} returned invalid or silent audio")
        return any(abs(a - b) > 1e-6 for a, b in zip(expected, actual))

    try:
        found = first_changed(VERSIONS, differs)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"FAIL sound history after {len(probes)} render attempts ({probes}): {error}")
        return 1

    passed = found == PLANTED and len(probes) == RENDER_LIMIT
    print(f"{'PASS' if passed else 'FAIL'} sound history: {len(probes)} renders for {VERSIONS} versions; "
          f"found {found}, planted {PLANTED}, expected {RENDER_LIMIT} renders (probes {probes})")
    return 0 if passed else 1


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} path/to/albus")
    with TemporaryDirectory(prefix="sound-history-", dir=Path.cwd()) as temp:
        sys.exit(measure(Path(sys.argv[1]).resolve(), Path(temp)))
