# Sound files that say more than their sound

Ilja, 27 Dec 2026: SFZ, more sound files, "a sound file that is more complex, where it shows like hit points", Acid WAV and Apple Loops.

## What opens

| File | Sound | What else is read |
|---|---|---|
| WAV | 8 to 32-bit, 32 and 64-bit float | Acid: beats, tempo, key, one-shot. Markers (`cue `). A sampler's key and loop (`smpl`) |
| AIFF, AIFC | uncompressed | Apple Loops: beats, key, major or minor, one-shot (`basc`). Markers (`MARK`) |
| CAF | PCM, AAC, Apple Lossless | Apple Loops: beats, key; their beat markers |
| M4A | AAC, Apple Lossless | |
| FLAC, MP3, OGG, AAC | | |
| RX2, REX, RCY | 16 and 24-bit | Tempo, beats, signature, slices, muted slices |
| SF2, SF3 | 16-bit, Ogg Vorbis | a whole sampled instrument |
| SFZ | WAV, AIFF, FLAC, OGG, MP3 beside it | a whole sampled instrument |

`loops/loop_info` reads what a file says; `files::Pcm::loop` and `smp::Pcm::loop` carry it. `files/alac` is our own Apple Lossless decoder.

## A loop in the song

- `timing::settleNewClip` is the one place for every new clip out of a file. A file that says its own tempo follows the song, also with
  Settings > Arrange > warp new clips off. A one-shot never does. Any other file is listened to as before.
- The tempo comes from the beats and the length, because that is exact; the written one counts when they differ by more than 2 %
  (a tail after the last beat). A tempo without beats is not believed: some programs write 120 into every file.
- Cut points stay with the recording (`Song::Audio::cuts`, `cuts` in the song file's list of audio). The Slices tab and the Slice window
  offer them as "Slices of file" and start with them; Split at hits cuts there. To Sampler and To pads work as for any other cuts.
- The Samples tab takes tempo and key from the file instead of listening for them.

## SoundFont and SFZ

File > Import > SoundFont or SFZ, dropped on the window, or from the Files tab. They become zones of the Sampler on a new track; a
SoundFont with several sounds shows its list first. The sounds go into the song, so it opens anywhere.

Zones say more than the Sampler zones window shows (keys: top of `native/instruments/sampler.cpp`); that window keeps what it does not show.

- Read: keys, velocities, root, tuning, key tracking, level, pan, loops (also "until the key goes up"), start, volume envelope, a low-pass,
  groups that stop each other, how much velocity counts, turns (`seq_position`, `lorand`), stereo pairs, `#include`, `#define`.
- Left out: modulators and LFOs, the filter's envelope, release samples, crossfades, other filters, effects, 24-bit parts of a SoundFont.
  SFZ controllers count as they stand at the start; of keyswitches the default one is read.
- More than 256 MB of sound: loudness steps are left out first, then keys, and the message says so.

## REX (.rx2, .rex, .rcy)

Ilja, 27 Dec 2026: "I would like to add rex, so .rx2. We do need that." Read by VelociLoops (`native/third_party/velociloops`, public domain;
Ilja allowed it on 28 Dec). Reason Studios' own library is not used: it is not free software and cannot be part of a GPL program.

- `loops/rex` gives the loop as it was recorded, between its two ends, with its tempo, beats and signature, and its slices as cut points.
  From there it is a loop like any other: warp stretches it, instead of moving the slices apart as ReCycle does. Slicing it to the
  Sampler or pads gives the other way.
- Muted slices and the gate are heard as silence; a loop with every slice muted plays whole. The level is that of the file (its default
  is 1.6 dB under the recording, as in other programs).
- Not read: the file's Transient Shaper (attack, decay, stretch), pitch, and creator's name. Files over 10 minutes are refused.
- Checked with the library's own test loops against its reference WAV files, and with 7,800 damaged files (no crash).

Test: `fortuan_native_loops_test`; the Sampler's zones: `inst_check sampler`. The small files in `native/app/tests/data` were made for the tests.
