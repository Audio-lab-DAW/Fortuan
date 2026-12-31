# Own tunings (30 Dec 2026)

Edit, Tuning… (`song.tuning`). From the Roast Room: "own tunings: load a scale file, or drag a key up or down".

## What the song keeps

`S.tun = {name, root 0..11, a4, c0, c:[cents of each step above the first note, the last one is where the scale starts again]}`.
None = the usual tuning: the file and what the engine gets are then letter for letter what they were before.
`app/song/tuning.h` changes it and reads and writes Scala files (.scl), `Song::setTuning` puts it into the song (one undo step, "Tuning").

- The first note keeps its usual pitch (at concert pitch A). A scale runs over the keys one after another: a 19-step scale repeats
  after 19 keys. At most 128 steps.
- A dropped .scl file opens the window with it. Keyboard maps (.kbm) are not read.

## How the engine hears it

`model/scene.h` puts one text on every instrument: `inst.tun = "<key of the first note> <shift> <step> … <round>"`, 1/1000 cent
(`model/song_tuning.h`). The engine makes a table of 128 keys of it (`engine/core/key_tuning.h`), once, when it changes. A change while the
song plays is a change of values: nothing is loaded again, held notes go on, the next note sounds there.

**Every instrument asks `tuned(key)` where it turns a key into a pitch** (`instruments/instrument.h`). Off, that is the key itself, one
branch, so untuned songs stay bit for bit what they were. A new instrument does the same, and `instruments/tests/tuning_check.cpp` finds
one that forgot: it plays a key with the tuning a half step up and wants the next key's sound.

Plug-ins that know MPE get each note's pitch as its own bend (`engine/plug/fingers.h`, `lend()`).

## What stays as it is

Drums and slices, audio, sung words, effects that follow notes (Comb, Lattice), plug-ins without MPE. A note slide between two keys
covers the usual distance between them.

## Ready-made ones and special pitches

`readyTunings()` and `readyPitches()` in `song/tuning.cpp` are the lists: add a line there and it is in every menu and in search.
Groups, by origin (Ilja's pick, 31 Dec): Arabic, Turkish, Persian, Asia, Pure and Historic, More Notes, Moods. A scale starts on the
song's key; Sikah, Huzam and Iraq start between two keys, so always on E or B. Scales of 5 or 7 notes lie on the keys one after the
other, no gaps (Ilja's pick): an octave of Slendro is five keys. The Arabic ones keep twelve keys, so a song's notes stay where they are.
**Preview** in the Tuning window plays the scale's own notes (`play`) on the selected track. Notes of the maqamat: maqamworld.com,
en.xen.wiki (Maqamat in maqamic temperament), Ableton's maqam guide.
What is played differs by town and player: the numbers are theory or measured averages, a place to start.
A pitch either sets A (432) or makes the nearest key sound exactly that frequency (`Tuning::hear`, C = 528, Om 136.1).
**A label says what the number is, never what it does to people.** No health claims.

`rest/tuning_menu.cpp` builds the menus and the search commands (`tuning.<id>`, `pitch.<id>`). It keeps two settings:
`tuning.mine` (own presets) and `tuning.new` (the tuning every new song starts with, `withNewTuning`).
Where it shows: Edit, search, and one quiet "Tuning" row at the end of the scale menus of the note editor (`moreKey`) and the
keyboard (`moreScale`). Nothing else: Ilja picked "As now".

## Checks

`tuning_check` (instruments), `tools/native-lab/nb_tuning_check.py` (while playing), `fortuan_native_clip_menu_test --only tuning` (files, window, undo).
