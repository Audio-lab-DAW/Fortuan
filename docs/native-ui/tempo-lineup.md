# The tempo follows a recording, and two recordings lined up (24 Dec 2026)

Numbers 39 and 40 of the advanced gestures. Both are in the clip's right-click menu, the Clip menu and the command palette
(`clip.tempoFollow`, `clip.lineUp`; no keys).

| File | What is in it |
| --- | --- |
| `timing/beats.*` | the beats in free playing (audio hits or notes). Pure logic |
| `timing/lineup.*` | which moment of a second voice is which moment of the lead. Pure logic |
| `timing/double.*` | a double worked out from one take, without a network. Pure logic |
| `timing/frames.*` | a sound as 5 ms frames of band levels, for all; with `voice` also the air (4.5 to 16 kHz) and the sung note |
| `timing/timing_util.*` | a clip's sound where it plays in the song, the picture view, the choice button |
| `timing/windows.h` | both windows made from an arrangement screen alone, without the app around it (for the Tips) |
| `timing/follow_window.cpp`, `timing/lineup_window.cpp` | the two windows; the second one also adds the commands |
| `song/tempo_follow.cpp` | the edits: `followPlan`, `followClip`, `lineUpClips` |
| `song/voice_lineup.cpp` | a lined-up clip later on (tighter, one spot by hand, checked), and doubles as tracks |
| `tools/native-app/timing_eval.cpp` | a bench with made-up players and singers |

## Make the tempo follow this clip

- For audio and MIDI clips. The window shows the recording, the beats that were found, the bar numbers and the tempo from beat to
  beat. Nothing is changed before Keep. Click a beat = beat 1 is here. Drag a beat = it belongs here, and the ones around it are
  found again. Half speed, Double speed. Tempo changes on every beat or on every bar. Listen plays it with clicks (a MIDI clip as
  plain tones).
- The clip keeps its seconds: the start, the length, fades, envelopes, notes, controllers, note versions and warp markers are all
  written anew in beats of the new tempo map. So do the clip's repeats, everything else that is selected, and (a switch, on) the
  audio clips without warp that play at the same moment: the other microphones of the same take.
- Beat 1 goes on the bar line closest to where it is. When the beats before it do not fit there, it goes to the next one. All of the
  staying clips move by the same distance; the window says how far.
- Other clips, automation lanes, sections and the loop stay on their beats. So automation on a track's own lane does not follow the
  recording's seconds (a clip envelope does).
- Before the clip the old tempo stays when another clip starts there, else the found tempo counts from the song's start. After the
  last beat the old tempo comes back when something plays there, else the average of the recording.
- Beats in a row that one tempo hits within 3 ms are one change of the tempo.
- Clips without warp keep their place in their recording although it is written in beats of the first tempo (`off`, gain line,
  Spectrum shapes are scaled with it).
- A staying clip is on its own afterwards: no longer a linked copy, warped together or part of a chain of repeats.
- One undo step.
- A recording trimmed to its first hit starts with a beat; a clip cut out of a sound that goes on does not.

## Line up with the lead

- Right-click the second voice. The lead is the track of another selected clip, else the closest track with audio at that moment;
  the window has a list of all others. More selected clips of the second voice's track move too.
- The window draws both with a line from every word to its twin; the line is green where they are together. Line up writes warp markers
  into the second clip only. The lead is never written, also when the two were linked or warped together.
- How tight (0 to 100 %) works before and after Line up; after it, it changes the same undo step as long as nothing else was
  edited. Another lead chosen after Line up starts from the clip as it was.
- The same word is looked for up to 0.8 s away.
- Warp that is off is switched on in Complex; a warp mode that is set stays.

- What gets a marker (`Pull::Kind`), the first counts most when two are close: an S, SH or F (its start and its end), the burst of a T, K
  or P, the start of a word, a syllable (the tone turns inside a word), the end of a word, a note that goes on into another one (only
  where the ones around it are more than 45 ms wrong: a slide has no sharp start).
- The notes help to find the way when both sing the same melody or the same distance apart (most frames within 1.2 semitones).
- `sure` is false where the two do not look alike, or where only one of them has an S or T. The window does not show this yet: how it
  looks waits for Ilja's pick (codes DV and PL of the singing pick page).

## What a lined-up clip keeps

Clip key `lup`: `{buf, of: [clips of the lead], tight, t: [{s, l, d, o, c, k, u}]}`. `s` = second of the clip's own recording, `l` = second
of the lead's recording, `d` = how much later than the lead it was sung, `o` = moved by hand, `c` = which clip of `of`, `k` = kind, `u` =
unsure. Nothing in it counts beats of the song, so it stays true when either clip is moved, cut or trimmed. A spot belongs at: the lead's
place now + (1 - tight) x d + o.

- `linedUpOf` reads it; it is empty when the clip's sound was exchanged since.
- `tightenLineUp(clip, tight)`, `moveSpot(clip, i, seconds)`, `checkSpot(clip, i)`: one undo step each, `live` for a drag. No markers pile up.
- When the lead was moved, the next of these calls follows it. Markers set by hand between two spots go along.

## Doubles from one take

`timing::makeDouble(lead, set)` sings the take again, without a network and without a download; 30 s of voice take about 0.3 s.

- Every word, syllable and note gets its own small distance (about 10 to 15 ms, never over 80), S and T a smaller one.
- Every note is some cents beside the lead's, and a held note's vibrato comes at another moment and wider or smaller. Slides and scoops
  between notes stay the singer's.
- Sung parts are put together period by period (pitch-synchronous overlap-add), the rest in pieces of 6 ms that fit onto each other. Each
  piece is read a touch faster (`size`, 0.25 semitones), so the voice is a little smaller and the noise of an S is not the lead's.
- S and T are `soft` dB quieter above 3.5 kHz, so that they are heard once. Bursts are not stretched.
- The same seed makes the same double; two seeds make two different ones for left and right.

`Song::addDoubles(clip, list)` puts them on tracks of their own below the lead: the lead's place, fades, warp, clip devices, sends and
output, no effects, 7 dB quieter. The clip keeps its settings (`dbl`: of, seed, tight, loose, size, soft) and its spots (`lup`), so it can
be pulled onto the lead or changed later (`redoDouble`). The sound itself is made off the audio thread and added with `addAudioAs` first.

## The Double tab of the clip editor

Ilja's picks DV1 and PL1, 28 Dec 2026: automatic, then fix, right on the clip. `rest/double_bar.*`, a tab of `ModeBar` beside All, Slices,
Spectrum and Silence; also "Double vocal…" (`clip.vocalDouble`) in the clip's menu. The clip shows the lead on top and a lane for every double.

- **Doubled by** is one list: Your take (worked out here) and My other takes. A network singer goes into the same list once it can sing; a
  choice that does nothing yet is not shown.
- **Double it** makes two doubles (seeds 1 and 2, a quarter of a semitone bigger and smaller, 70 % left and right). **Line up** pulls all takes
  that were found onto the lead. Each is one undo step. The button goes when its work is done.
- **Which clips are takes** is heard: audio that plays along for at least half of the lead, lined up on trial, and `timing::alike` from 0.4 on.
  Measured on VocalSet: the same singer's second take 0.72 to 0.84, another singer or another song 0.06 to 0.49, bass, drums and pads
  below 0.1. What is left out stands in the same list with its tick off. At most eight clips, the closest tracks first.
- **Lanes**: from the lead's place a line goes to the word's own place, so upright means together. Orange = unsure: a click says it is right.
  Dragging moves the word, a double-click puts it back. The speaker at the name turns the double off (the track's mute).
- **Tight**: worked-out doubles are sung anew (`redoDouble`), takes get other markers (`tightenLineUp`). **Level** is the clips' gain against
  the lead's, **Width** the tracks' pan, both live (`mixDoubles`). **Soften S**: sung anew, or the De-ess of the take's clip.
- Listening, singing and the waves run in the background jobs; the picture is drawn with the arrangement, nothing in it runs by itself.
- Opened from a double or a lined-up take, it shows the lead with all of them (`leadOf`).
- `InClipEdit::hint` gives an editor inside a clip its own words in the bottom line.
- Tests: `fortuan_native_clip_menu_test --only double`.

## Measured on real singers

VocalSet (CC BY 4.0), 18 singers, three songs, each singer's straight and vibrato take without a click, put to the same length first:

| | Before | Old way | Now |
| --- | --- | --- | --- |
| S and T, middle one, three songs | 88, 159, 224 ms | 17, 13, 14 ms | 4, 4, 8 ms |
| the same, one in ten is worse than | | 122, 66, 108 ms | 58, 18, 28 ms |

"Old way" is measured with its reach of 0.5 s, "now" with 0.8. The S and T were found by a second program, not by the one that lines up.
A part of what is over 40 ms (3 to 12 %) is an S that only one of the two takes has.
With doubles made here, where the true place of every word is known: words, S, T and syllables 2 ms off in the middle, notes in a slide 12.

Not judged by ear yet, not tried on rap, on a choir or on a voice with the band behind it.

## How well it works (made-up recordings, `timing_eval 40`)

Beats within 40 ms of the played ones, 16 bars at 70 to 150 BPM. "Half / double" is one press of a button away.

| Playing | Tempo wanders 3 % | 10 % | 20 % |
| --- | --- | --- | --- |
| drums | 60 right, 40 half / double | 75, 25 | 87, 10 |
| strummed guitar | 95, 5 | 92, 5 | 90, 2 |
| piano | 82, 17 | 97, 2 | 82, 7 |
| few notes | 62, 32 | 45, 45 | 35, 42 |
| long rests | 85, 5 | 65, 12 | 32, 5 |

Beat 1 was right in all of the right ones; these players always accent it, so expect less from real playing.

Words, start against start: a double 115 ms apart before and 4 after, a third above 143 and 2, an octave 117 and 4, a DI and an amp
90 and 2, sung without gaps 125 and 3. The worst single word was 89 ms off (the octave), 2 in 100 were over 40.

Not done: the tempo following has not been tried on real recordings; a recording whose tempo changes by more than 40 % within itself is not followed.
