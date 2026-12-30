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
5. `ear_run.cpp` and `measure.py`: the real C++ ear against the notes that were played. MODE=late counts as "Exact, for clips" hears.
