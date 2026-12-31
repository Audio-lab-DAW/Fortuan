# Changeable copies: Freeze that keeps dials

Ilja, 28 and 30 Dec 2026. A track's instrument (one of ours, or a plug-in) is recorded with its dials in several places. The track then
plays the recording: clips stay open, up to eight dials still turn, and the plug-in is no longer needed. For heavy tracks, for Fortuan OS,
and for a producer who does not have the plug-in.

## In the app

- Freeze track asks as before and has a third answer, **Keep dials…**. Also in the track menu, in the Mixer's list of heavy tracks, and
  as the command `track.keepDials`.
- Whole keyboard (30 Dec): instead of the notes of this song, a recording every few keys from C1 to C7 (wider where the track
  plays further), in several touches: the copy is then an instrument to play. Light (every 6 keys, 2 touches), **Standard**
  (every 4, 4; recommended and preselected), Fine (every 3, 6), Every key (8). Each choice shows its size. A track without notes
  starts here. A row "For" sets it: This song (only its notes), Instrument (★ Standard), Live (★ Fine), Sending (★ Light),
  with a line saying what the choice does (Ilja, 31 Dec: purpose and descriptions). Not for drum kits: a key without its own recording is moved up to two half steps.
- The window (`copies/window.cpp`): a "Kind" row, Snapshot (samples only) or Dynamic snapshot; up to eight dials (four chosen at first), each with its steps as dots (drag for more or fewer, 2 to 9, five at first), up to
  four more versions of the sound, Small or Full, and the size before anything is recorded.
- "Every plug-in track": records each plug-in track, one after the other, with the same kind, purpose and closeness.
- Settings > Plug-ins > Copies: Small or Full, for new copies.
- The copy is a device: its dials keep their keys, so lanes, modulators and controllers go on working. Added: Filter, Attack, Release,
  Drive, Space, One voice, and a blend dial for each version.
- Unfreeze brings the real instrument back with the dials as they were turned.

## How it works

1. `copies/copies.cpp` makes a plan: the dials (what is automated first, then `recipes.inc` for known plug-ins, then main dials), the
   notes the track plays (at most twelve), and the runs: the sound as it is, a softer one, every step of every dial alone, the versions,
   and up to sixteen places with several dials moved at once.
2. `Song::copyScene` makes a scene with only that instrument and those notes; 421Thalamus renders it beside everything else (four at a
   time for our own instruments, one for a plug-in, whose dials are held by lanes that stand still).
3. `instruments/pcopy_map.h` measures each note: 32 bands, 40 moments, in dB. That map is kept for every run. Audio is kept for the base
   and the ends of each dial (Small) or for every run (Full).
4. `instruments/pcopy.cpp` (`pcopy`) plays the nearest kept run and bends its bands to what the map says for the dials' place
   (radial-basis weights over the runs). On a recorded place nothing is bent: that is the recording itself.

The song holds it in the instrument: `preset` is `pcopy~name~colour~dials~versions` (all the catalog needs, `devices/copy_def`), `cp` the
runs with their audio parts, `orig` the real instrument.

## What it measures (30 Dec, `pcopy_check table`)

Mean difference of the bands to the real instrument, in dB; in brackets with the dials ignored.

| Instrument | Untouched | One dial | All four at once |
| --- | --- | --- | --- |
| Analog | 0.4 | 2.3 | 5.1 (12.8) |
| Wavetable | 0.1 | 3.0 | 6.4 (23.3) |
| FM | 0.1 | 1.8, Full 1.1 | 7.6 (14.6) |

So a copy is the sound as recorded, close with one dial, and only like it with all dials far away. FM is the weakest.
Full is hardly closer than Small: its map is the same, only fewer bands have to be bent.

Real plug-ins on Ilja's Mac mini (`--plug`, start patch, the four dials it proposes; "itself" = the plug-in against itself, played twice):

| Plug-in | Itself | Untouched | One dial | All four | In the song |
| --- | --- | --- | --- | --- | --- |
| Pigments | 0.3 | 0.5 | 2.7 (10.1) | 6.9 (17.4) | 2.1 MB |
| Serum 2 | 0.9 | 0.2 | 2.8 (3.6) | 4.8 (7.2) | 5.5 MB |
| Twin 3 | 2.0 | 1.5 | 2.1 (3.3) | 2.8 (6.4) | 4.2 MB |

Weakest: the first step away from an end of a dial that changes everything there (Serum's wavetable place at 0.12: 13.6). More steps on
that dial help. In Serum's start patch the filter is off, so its dials hardly say anything there.

Ten held notes cost 1 % of a core untouched and 3.4 % with dials moved.

## Not in it

Copies of effects, a pad between versions, a copy that steps in by itself where a plug-in is missing, and the question before a copy
leaves this computer. Instruments that listen or sing (Vocoder, Vocal) can't be copied.

## Checks

`pcopy_check` (the instrument alone) and `fortuan_native_copies_test --engine` (question, window, recording, saving, undo, Unfreeze).
`--plug NAME` measures an installed plug-in.
