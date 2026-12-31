# Headphone correction

Ilja, 31 Dec 2026: head microphones make headphone calibration easy, "I personally don't have that ... maybe we can find ways for
people who don't have it. Be creative."

**Not yet judged by ear on real headphones.** The checks use made-up ears and the null device's cable.

- **Where:** menu Transport > Headphone Correction, Settings > Live, the command `head.correct`.
- **Where it sits:** where room correction sits, at the very end of what the device plays. Never in an export, a recording or the song.
- **One output:** headphones are kept with the output they are used on and are silent on any other.

## Published curve
The model's parametric EQ from OPRA (https://github.com/opra-project/OPRA, data CC BY-SA 4.0), about 6200 models compiled in
(`native/app/res/headphones/opra.tsv`, rebuilt by `tools/native-app/make_headphones.py`). It is an average pair: not your pads, not
your head. A model that is not listed can still be matched by ear.

## Matching by ear
Noise a third of an octave wide at 1 kHz, then at another pitch: make the second as loud as the first. Nine pitches in chance order,
each starting up to 6 dB off. Then the same on speakers. What is added is (on headphones) minus (on speakers), so the listener's own
hearing drops out (`native/dsp/al_headfit.h`). Without the speaker round average hearing (ISO 226) is assumed and only half of the
difference is used, at most 6 dB. More rounds are averaged.

Loudness matching is rough, a few dB from try to try, and says least in the bass and above 8 kHz.

## Ideas, not built
Lavalier microphones at the ear canal, checked against a reference microphone first. A phone on a flat board for left against right
and worn pads. Left and right matched apart. Blind rounds that compare corrected with not corrected.
