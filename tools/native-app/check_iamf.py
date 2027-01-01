#!/usr/bin/env python3
"""Decode the files test's exports with AOM's iamfdec and check the stereo PCM."""

import subprocess
import sys
import wave
from pathlib import Path


def pcm(path):
    with wave.open(str(path), "rb") as wav:
        layout = (wav.getnchannels(), wav.getsampwidth(), wav.getframerate())
        if layout != (2, 3, 48000):
            raise SystemExit(f"{path}: expected stereo 24-bit / 48 kHz, got {layout}")
        return wav.readframes(wav.getnframes())


def decode(decoder, source):
    decoded = source.with_suffix(".decoded.wav")
    decoded.unlink(missing_ok=True)
    subprocess.run(
        [decoder, "-i0", "-o3", str(decoded), "-s0", "-r", "48000",
         "-d", "24", "-disable_limiter", str(source)],
        check=True,
    )
    return pcm(decoded)


def main(decoder, out):
    out = Path(out)
    expected = pcm(out / "iamf-reference.wav")
    actual = decode(decoder, out / "iamf-roundtrip.iamf")
    if len(actual) != len(expected) or not expected:
        raise SystemExit(f"IAMF duration changed: expected {len(expected) // 6} frames, got {len(actual) // 6}")
    max_error = 0
    for i in range(0, len(expected), 3):
        a = int.from_bytes(actual[i:i + 3], "little", signed=True)
        b = int.from_bytes(expected[i:i + 3], "little", signed=True)
        max_error = max(max_error, abs(a - b))
    if max_error > 1:
        raise SystemExit(f"IAMF samples differ from WAV by up to {max_error} LSB")
    print(f"libiamf decoded {len(actual) // 6} stereo frames with at most {max_error} LSB difference")

    if not any(decode(decoder, out / "Fractals IAMF.iamf")):
        raise SystemExit("Quick Export decoded to silence")
    print("libiamf also decoded the Quick Export mix")


if __name__ == "__main__":
    main(*sys.argv[1:])
