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
- Every dial but Echo is a knob of the song (`ArrangeScreen::turnKnob`): a lane, a modulator or a controller moves it too.
- The real voice in the window (Ilja, 29 Dec: the old sketch voice is not a real voice and never stands in for one). The old
  voice is shown only as **Robot effect**: a card of its own after the six singers. While the network is not on the computer
  the Voice step offers its download (size, Get real voice). The drop-down offers only what can sing now (SoulX). How far the
  lines are comes from `Keeper::state`, told through `Host::shows`, `vocal::singerShows`.
- The orange line in the melody is the pitch that was really sung, measured in the finished line, every 20 ms. A line that is not sung yet
  has a faint one, how it is meant. The two dots of a picked note and **Draw pitch** change it; the line on screen follows at once, and the
  voice when it is sung again. **As sung** takes the changes of the picked note away, or all of them when no note is picked:
  those notes have a thicker, bright yellow line. Words keep off the line.
- In the melody: silent notes are hollow, with "Being sung" (never sung), or "No voice yet" (network not here; Play then
  points at Get real voice). An edited line keeps its notes and says "Renewing". The top row counts in percent.
- Test: `native/app/tests/vocal_window_test.cpp` uses every control and saves a picture of each state.

## Quick settings in the Mixer

A Vocal channel has "Singers N" under its instrument. A click opens the channel at its quick settings (`MixerPanel::kSecVocal`), a
double-click opens the Vocal window on that track. The Stage view's panel shows the same for a picked Vocal. One drawing for both:
`native/app/mixer/vocal_quick.{h,cpp}`.

- Six dials: Lead, Doubles (rhymes and ad-libs with them), Harmony, Width, Distance, S sounds. They are the knobs
  `i:<track>:vlead | vdbl | vhar | width | vdist | vess`, so lanes, modulators, controllers and undo work as everywhere. In the hand a dial
  says its percent; a double-click puts it back. With a real singer (not `song::vocals::robot`) S sounds does nothing, whoever else sings: it is dimmed,
  "Robot effect only". The same goes for Human, Power, Breath and Tune in the Vocal window.
- A chip for each singer in its colour: a click silences that one (`vox.crew[].off`), struck out while silent. One more of a
  kind has its number ("Double 2", `vocal::singerNames`), here, on the stage and in the Vocal window.
- Edit voice opens the Vocal window.
- In a low Mixer rows of chips go first, then the second row of dials; the last chip then says how many are left out ("+4").
- `catalog.json` marks the eight settings `apart`: knobs of the song that the device's own card does not show (`dev::ParamDef::apart`).

## One stage

The Vocal window's Sound step and the Mixer's Stage view show the same singers. There are two places, both in the song: the channel's
(`t.sp`, metres, as for every channel) and a singer's inside the group (`vox.crew[].x`, `.y`). The rest is worked out, never saved:

1. As heard: `fm::vocals::heardAt` puts Width and Distance on top, the same sum as the engine's. `writtenAt` is the way back.
2. In the room: `stage::crewArea`, `crewSpot`, `crewFrom` (`mixer/stage_song.h`). Sideways across the line from the listener to the channel, 0.55
   of its distance (a full pan sits at a loudspeaker, 30 degrees), times the channel's own width in the room; the back is up to 3 m further
   along that line. Near a wall the area keeps its width: it gets less deep (1 m at least), then comes towards the listener on that line.
   Balls that would cover each other in the picture stand 1.6 radii apart (`StagePane::spaceCrew`); the song's places stay, and a drag starts where the ball is seen.

- Only a picked Vocal shows its singers, on the floor under its ball, in the outline of the area they can stand in. The ball takes all of them
  along; a singer dragged alone changes only its own `x`, `y`. The lead finds the middle by itself. Without Width a drag leaves left and right as
  they are, with all the Distance near and far.
- In the hand only the engine hears it (`song::vocals::liveSinger`, the keys `vp.<singer>.x` and `.y`): the choir is not built anew, no line starts
  again. Letting go writes the song once, one undo step. The other window moves along meanwhile (`StagePane::singerMoved`, `MixerPanel::singerHeld`).
  A drag that ends with nothing written sends the song's place to the engine again (`song::vocals::storedSinger`).
- What it sounds like: the room, its echoes and the headphone sound belong to the channel as a whole. Left and right of a singer is the Vocal's
  own stereo picture, near and far its loudness and dullness.
- A Vocal in a group that is "In the room" as a whole has no ball, so no singers either.

Tests: `vocals_test`, `vocal_window_test`, `mixer_test --only vocal`, and with the engine `mixer_test --only vocalEngine`.

## The rap grid (`vocal/flow.cpp`)
- In rap mode the Flow step shows `FlowGrid` instead of the melody grid: one bar a row, four in sight (the wheel scrolls, the playing bar comes
  into sight), quarter-beat steps, or thirds of a beat when the notes are counted in threes (`vox::tripletGrid`, nothing is saved for it).
- A block is a syllable; its colour is its rhyme, a tall one is accented. Drag moves it by steps between its neighbours (the one before is
  shortened, one undo step), a click switches the accent (`setAccent`: higher and louder, as a flow writes one), a double-click its word.
- Kick and snare above come from the first kit track that plays under the clip (`drumMarks`); a bar with other drums shows its own marks on
  its row. No kit: a plain backbeat, drawn dim.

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
  Doubles (`vdbl`) turns the answers too, on top of `vans`. `vlead`, `vdbl`, `vhar`, `vess`, `vdist` and the knob `width` are the Mixer's six quick settings. A singer also has a level (`vol`) and a place of its own in `vox.crew`.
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
