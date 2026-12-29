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
For a real singer they count from what was sung: 1 = as sung, 0 = none, 2 = twice as much.

## The window

`native/app/vocal/` (wave 2, 28 December 2026): four steps in one window, Voice, Words, Melody, Sound. It opens from the Vocal
device (Words & melody), from a Vocal clip's menu (Sing words) and from the command palette (Vocal window). It works on the
picked clip of a Vocal track, else on the track's clip with words; with no Vocal track the first typed words make track and clip.

- A melody the window wrote is written anew when the words, the singer or the Fits choice change. A melody changed by hand stays,
  and the new words go over its notes.
- Echo is the mix of an Echo delay on the track, put there by the dial's first turn. Shine is the instrument's `vair`.
- The real voice in the window (Ilja, 29 Dec: the old sketch voice is not a real voice and never stands in for one). The old
  voice is shown only as **Robot effect**: a card of its own after the six singers. While the network is not on the computer
  the Voice step offers its download (size, Get real voice). The drop-down offers only what can sing now (SoulX). How far the
  lines are comes from `Keeper::state`, told through `Host::shows`, `vocal::singerShows`.
- The orange line in the melody is the pitch that was really sung, measured in the finished line, every 20 ms. A line that is not sung yet
  has a faint one, how it is meant. The two dots of a picked note and **Draw pitch** change it; the line on screen follows at once, and the
  voice when it is sung again. **As sung** takes the changes of the picked note away, or all of them when no note is picked.
- In the melody: silent notes are hollow, with "Being sung" (never sung), or "No voice yet" (network not here; Play then
  points at Get real voice). An edited line keeps its notes and says "Renewing". The top row counts in percent.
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

A network sings the lead, the doubles and the harmonies line by line, in the background. Nothing stands in for it: a line that was never
sung is silent, and a line that was edited goes on in its last version until the new one is there, which is then heard from its next start
(Ilja, 29 December 2026). The voice the engine makes by itself is a choice of its own, shown as "Robot effect". SoulX-Singer is the first network (few-step weights, four steps; Ilja approved that sound on 28 December 2026).

| Part | Files, all in `native/app/singer/` unless said |
| --- | --- |
| The optional download (722 MB) and its window | `singer_files.*`, `download_window.cpp`; the file comes from the release `singer-models` (`singer-models.yml`) |
| Every singer's part cut into lines (read by the engine's own `Choir`, so part numbers agree), each with a key made of words, notes, lengths, singer and take | `lines.*` |
| The pitch that was sung, every 20 ms, looked for around the notes | `pitch.*`; it lies in the finished line's file, in a part of its own (`sung_file.*`) |
| What someone changed, put onto that pitch | `shape.*` |
| The changed stretch of the second singing, put into the first | `graft.*`, in `fortuan-singer` |
| What is sung next, what is kept, what the engine gets | `keeper.*`, wired in `core/app_sing.cpp` |
| What a network has to be able to do | `network.h`: sing one line, stop, rest |
| SoulX behind it | `network_soulx.cpp` starts `fortuan-singer` (`sing_main.cpp`, `soulx.*`), a program of its own beside the app |
| The six singers' voice samples | `voices/`, made from VocalSet by `tools/soulx-lab/make_voices.py` |
| Finished lines on their way to the instrument | `native/engine/core/sung_shelf.h`, `Ready` in `native/instruments/vox.h`, scene key `vn` |
| Checks | `tests/singer_test.cpp` (with `--real PROGRAM WEIGHTS`: a real song), `tests/singer_dl_test.cpp`, `vox_check` |

- Order: the line edited last, then from the playhead on. A line that is changed while it is sung is stopped.
- It waits while something records and while Energy saver holds background work. Without an Apple Silicon chip it also waits while the song plays.
- Finished lines stay in `sung/` of the settings folder (600 MB at most), so a song opened again has them at once, also without the network.
- Sung freely, from the notes alone, is how it sounds best (Ilja, 29 December 2026; made-up curves sounded "a little robotic"). So a line is
  sung along a pitch only where someone changed one: a dot (`sc`, `vb`) or a drawn pitch (`nex.ps`, also the note editor's slide). It
  takes two steps: freely, under the key without the changes, then along its own measured pitch with the changes on top. The network gets
  that pitch in place of the note numbers, and only the changed stretch is used; the rest stays sample for sample as it was.
- The pitch also tells the network when consonants are due (0 = none there), so silent places are never filled. Measured: its own pitch given
  back unchanged, all six voices follow it within 4 to 6 cents.
- After a minute without work the program ends and gives its memory back.
- The lead's lines come before the other singers' at the same place. A double is a take of its own: another seed, and up to 20 ms early or late.
- A line's last note gives up to about half of itself so that .3 s are free before the next line: without a breath two lines run into each
  other and swallow the last and the first consonant. A line on the song's very first beat has no time for its first consonant; start at bar 2.
- Each syllable goes to SoulX as a word of its own. Given the whole word, it sang "until" on the first note and only held the second.
- Up to 6 % off its tempo a finished line still sounds (it begins on its beat) until it is sung again; further off it is silent.
- Keys played by hand give a plain soft tone, so one finds the melody without the robot voice.
- A line that fails twice stays silent. An export with unfinished lines says so.
- A window reads `AppCore::singer()`: `state(track)`, `lineIs(track, beat)`, `renews(track, beat)` and
  `pitch(track, from, to)`; `openDownload(ai, "soulx")` asks for the download.

`vox.alg` says which one the user chose: `soulx` (a real singer, the first choice) or `sketch` (the robot effect). The scene key `vn` is
missing for the robot effect, 16 zeros while nothing is finished, and else the name of the set on the shelf.

## Limits

- The throat's knobs shape the robot effect only.
- English only. Other languages need a list and sounds of their own.
- Chance on a sung note is decided once, not each round.
- Notes without words that overlap a sung clip on the same track are silent there.
