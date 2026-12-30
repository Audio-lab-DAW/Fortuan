# Play styles (task PS1)

In Live, recorded layers can go to a track for each way of playing. Switch: Record button's right-click menu, "Split layers by
play style" (`live.splitStyles`, command of the same name). Off until switched on. Code: `files/play_style.h` (the reading),
`files/note_rec.h` (`splitStyles`), `files/live_rec.cpp`.

| Style | How it is found | Track |
|---|---|---|
| Run | one note after another, closer than your "fast" gap | `<name> Runs` |
| Repeat | same key again within two fast gaps | `<name> Runs` |
| Chord | two or more keys within 0.12 beats | `<name> Chords` |
| Stab | short, separate, not fast | `<name> Chords` |
| Pad | held for your "long" length or more | `<name> Pads` |
| Line | slow single notes | stays |

"Fast" and "long" are learned from what you play (8 notes or more), inside fixed bounds, and kept while the app runs.

- A new track is a copy of the armed track with its instrument. It is marked (`styleOf`), so a track that only has the same
  name is never written to.
- A new track loads the song again. It is made when a round is over, never by the early write.
- Drum kits and held tracks are not split.
- It sorts what is recorded. It does not choose a sound while a key goes down: whether a note is a pad is known only later.
- The first note of a roll, and the first two of a trill, read as Run.

## What else can be read from notes (not built)

| Style | Sign in the notes |
|---|---|
| Arpeggio | evenly spaced notes that walk the tones of one chord |
| Trill | two keys taking turns, fast |
| Strum or rolled chord | several keys, a few hundredths of a second apart, all then held |
| Legato, staccato | note ends overlapping the next start, or far short of it |
| Glissando | many neighbouring keys, very fast, one direction |
| Two hands | two streams apart in pitch that move on their own ("voice separation") |
| Accents, groove | velocity and distance from the grid |

Research: keys of a chord are seldom struck at exactly the same time, and the melody key often leads by some tens of
milliseconds ([Goebl 2001](https://iwk.mdw.ac.at/goebl/papers/Goebl_JASA2001_melodyLead.pdf)), so a chord needs a time window.
Splitting one stream into voices is its own field, for example
[McLeod's HMM voice separation](https://apmcleod.github.io/pdf/VoiceSeparation.pdf), made for whole performances, not for the
moment a key goes down.
