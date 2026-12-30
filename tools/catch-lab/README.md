# Catch: how its ear is taught and measured

`catch.net` is the network that hears the notes (880,000 numbers, one byte each). The app has it built in (`native/instruments/catch_net.cpp`,
made from this file by CMake). Read by `native/instruments/catch_ear.h`.

It hears 200 times a second, for each of 69 notes (E1 to C8), whether the note was struck 10, 15, 20 or 30 ms ago and whether it sounds.

1. Sounds to learn from: [GuitarSet](https://zenodo.org/records/3371780) (CC BY 4.0) with the notes of each string; the same through made-up
   amplifiers (`amp.py`); phrases and chords played by our own instruments' presets (`own.py`); made-up tones (`synthset.py`).
   Players 04 and 05 of GuitarSet and 60 of our presets are kept out, for the test.
2. `feat.py`: what the network sees (three windows of 186, 46 and 12 ms).
3. `train2.py STEPS OUT.pt THREADS [GO_ON_FROM.pt]`: teaches it, on a processor, about an hour with four cores.
4. `export.py`: `OUT.pt` to `catch.net`.
5. `ear_run.cpp` and `measure.py`: the real C++ ear against the notes that were played. MODE=late counts a note up to 80 ms after its start, not 50.

Measured 30 Dec 2026, the C++ ear, 24 recordings by two guitarists it never heard (F: 100 = every note, none made up):
67, single lines 81 and chords 63; 73 when a note may be 80 ms late. Half of the notes are there within 16 ms. In Python, under the same rules,
the network of 26 Dec reached 65 and this one 68.
Our own instruments, 60 presets it never heard, 16 notes a second: 43, the network of 26 Dec 36 (in Python).
