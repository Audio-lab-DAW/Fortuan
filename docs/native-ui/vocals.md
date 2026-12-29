# Words that are sung and rapped (Throat, 28 December 2026)

The song keeps words, Vocal sings them. The window and the lining up of takes come from other parts and use what is here. Nothing here draws, and no look or name is decided here.

## Where things are

| Part | Files |
| --- | --- |
| Words and sounds: 125,000 English words, syllables, rhymes, a guess for words that are not in the list | `native/singing/words.*`, `words.bin` (made by `tools/singing/make_words.py`) |
| Melodies, flows, harmonies, the six singers | `native/singing/tune.h` |
| What the song keeps, and the score made from it | `native/model/vocals.h` (the format stands at its top), `scene.h` |
| Everything a window needs, each call one undo step | `native/app/song/vocals.h` |
| The voice | `native/instruments/vox.h`, `thrt.cpp` |
| Checks | `native/instruments/tests/vox_check.cpp`, `native/app/tests/vocals_test.cpp` |

The instrument is shown as Vocal (Ilja, 28 December 2026); its type stays `thrt`. The effect of the same type is shown as Talk Box.
Slide and vibrato of a note are its own once they are set (the window's left and right dot); without `sc` or `vb` the singer decides.

## The window

`native/app/vocal/` (wave 2, 28 December 2026): four steps in one window, Voice, Words, Melody, Sound. It opens from the Vocal
device (Words & melody), from a Vocal clip's menu (Sing words) and from the command palette (Vocal window). It works on the
picked clip of a Vocal track, else on the track's clip with words; with no Vocal track the first typed words make track and clip.

- A melody the window wrote is written anew when the words, the singer or the Fits choice change. A melody changed by hand stays,
  and the new words go over its notes.
- Echo is the mix of an Echo delay on the track, put there by the dial's first turn. Shine is the instrument's `vair`.
- No algorithm menu yet: it shows once a voice network is there.
- The real voice in the window (Ilja, 29 Dec: the old sketch voice is not a real voice and never stands in for one). The old
  voice is shown only as **Robot effect**: a card of its own after the six singers. While the network is not on the computer
  the Voice step offers its download (size, Get real voice). The drop-down offers only what can sing now (SoulX). How far the
  lines are comes from `Keeper::state`, told through `Host::shows`, `vocal::singerShows`.
- Test: `native/app/tests/vocal_window_test.cpp` uses every control and saves a picture of each state.

## In the song

A clip has `voc` (the text, sing or rap, the take of each line), a note has `ly` (its letters, its sounds, line, word, slide, vibrato,
accent, end), the Throat has `vox` (who sings, the other singers and where they stand), the song has `say` (its own way to say a word).
They are plain keys, so copies, undo, versions, the launcher and older files need nothing of their own. The pitch drawn by hand is the
note editor's own `nex.ps`.

- More syllables than notes: the longest notes are split (`ly.x`), and are whole again when the text gets shorter. Fewer: the vowel is held.
- An empty clip gets a melody over the song's chords, or a flow in rap mode.
- `setWord` on one note changes the text too, so box and notes never say two things.

## To the engine

The scene hands the instrument a score in song beats: `vs` (the notes with their sounds), `vr` (where clips with words lie), `vk` (scale and
chords, only when harmonies sing). It is made anew for every scene and never saved. In `vr` the clip's own notes are left to the score. A
Throat without words gets none of the three and runs the old code, bit for bit.

- A singer plans 0.8 s ahead, so a consonant lies before its beat, across the loop's end too (`Instrument::songLoop`).
- Knobs and tempo are heard at once: nothing is rendered beforehand.
- A key played by hand sings: the word that is due, or the next one while the song stands.
- `vlead`, `vdbl`, `vhar`, `vans`, `vess` (100), `vtune` and `vdist` (0) are live numbers in percent: lead, doubles, harmonies, answers, sharpness of an s, how exactly on the note, how far away.
  With the knob `width` they are the mixers' six quick settings. A singer also has a level (`vol`) and a place of its own in `vox.crew`.
- The loudness of a vowel changes a lot with the note (its overtones fall beside the mouth's resonances); `Line::level` evens most of it.
- New clips of a Throat with words go to the engine with the whole scene, not through the quick clip swap, because the score is part of the instrument.

## The real voice

The sketch sings at once. Behind it a network sings the lead line by line, and a finished line takes the sketch's place with a short
crossfade. SoulX-Singer is the first network (few-step weights, four steps; Ilja approved that sound on 28 December 2026).

| Part | Files, all in `native/app/singer/` unless said |
| --- | --- |
| The optional download (722 MB) and its window | `singer_files.*`, `download_window.cpp`; the file comes from the release `singer-models` (`singer-models.yml`) |
| The score cut into lines, each with a key made of words, notes, lengths, singer and take | `lines.*` |
| What is sung next, what is kept, what the engine gets | `keeper.*`, wired in `core/app_sing.cpp` |
| What a network has to be able to do | `network.h`: sing one line, stop, rest |
| SoulX behind it | `network_soulx.cpp` starts `fortuan-singer` (`sing_main.cpp`, `soulx.*`), a program of its own beside the app |
| The six singers' voice samples | `voices/`, made from VocalSet by `tools/soulx-lab/make_voices.py` |
| Finished lines on their way to the instrument | `native/engine/core/sung_shelf.h`, `Ready` in `native/instruments/vox.h`, scene key `vn` |
| Checks | `tests/singer_test.cpp` (with `--real PROGRAM WEIGHTS`: a real song), `tests/singer_dl_test.cpp`, `vox_check` |

- Order: the line edited last, then from the playhead on. A line that is changed while it is sung is stopped.
- It waits while something records and while Energy saver holds background work. Without an Apple Silicon chip it also waits while the song plays.
- Finished lines stay in `sung/` of the settings folder (600 MB at most), so a song opened again has them at once, also without the network.
- After a minute without work the program ends and gives its memory back.
- A line that fails twice keeps the sketch. An export with lines in the sketch voice says so.
- A window reads `AppCore::singer()`: `state(track)` and `lineIs(track, beat)`; `openDownload(ai, "soulx")` asks for the download.

`vox.alg` says which one the user chose: both (SoulX leads, Scylla's Band doubles; the first choice), one of them, or the quick sketch.
A menu must not offer what does nothing yet: Scylla's Band is not built, so doubles and harmonies are the sketch.

## Limits

- The drawn pitch, slide and vibrato and the throat's knobs shape the sketch only; the network sings the notes its own way.
- English only. Other languages need a list and sounds of their own.
- Chance on a sung note is decided once, not each round.
- Notes without words that overlap a sung clip on the same track are silent there.
