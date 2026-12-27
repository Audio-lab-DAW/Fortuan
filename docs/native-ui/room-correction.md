# Room correction

Ilja, 27 Dec 2026: "let's definitely add a room corrector feature where you can connect a microphone and start doing room correction
for the location that you're in or a venue", also in the normal version, "part of the live feature". Second version the same day: no Start,
any spot in any order, measure again, several passes, a curve that grows while it is measured, Apply, and "a world-class algorithm".

**Tried only in rooms made by arithmetic and over a cable. Not yet in a real room, with a real microphone or a real speaker.**

- **Where:** the Live menu, Settings > Arrange > Live, the menu Transport > Live, the command `room.correct`.
- **Where it sits:** at the very end of what the device plays (`native/engine/mix/np_room.h`), behind every meter. Never in an export, a
  recording or the song.
- **Apply:** measuring and settings change the curves on screen at once and the sound only at Apply. `preview` lets you hear it before.
  Compare plays the sound without the correction, as loud as with it, because the louder one always seems the better one.
- **A place** belongs to the output it was measured on; on another output it rests, and with Bit-perfect too. It stays on when Live goes off.
  Places are in `rooms.json` in the settings folder with everything that was heard, the sound below 1.6 kHz included, so another
  target, microphone type or a better algorithm needs no new measurement.
- It never stops a song by itself: with the song playing it asks to stop it first.

## The window (`core/room_window.cpp`)

Ilja picked it on a page of working drawings, 27 Dec 2026 (line IN1 LY1 LV3 OR2 GD2 RM1 SP1 TH2 AP2, then: room a little larger, any
microphone with a rating, 1, 3 or 5 spots, a small speaker).

- **Top row:** input and its level, the microphone's kind with stars, a question mark (the nine kinds, best to worst, what Fortuan does
  with each; a click on a row uses it), then speakers, Place, Room, For whom and the place's name.
- **Left, the room from above.** Where you listen comes first, since levels and timing are set from it; until then the other spots are faint.
  After that any spot in any order. The next free one has a dashed ring, nothing moves there by itself. A measured spot has a tick, `×2`
  for more passes, `1/2` for a shotgun that still has to be aimed away. Under it: Measure, Passes (1, 2, 4, and Add a pass), how loud,
  Clear spot. How many spots there are goes by For whom: 5 for you, 7 for a group, 9 for the whole room (3 are enough for Apply). Then a card with the microphone seen from the side and where it goes, in metres from spot 1.
- **Right, the curve.** While the tone plays: the room's own noise dotted, each speaker's curve growing behind a dot. Else: what was
  heard, a faint band for how far the spots differ, the aim dashed, and After (dashed until you hear it). The parts a microphone of this
  kind cannot judge are grey. Under it Even, Warm, More bass, Amount, Timing.
- **Bottom:** Reset all, how well it holds elsewhere, Before and After (equally loud; before Apply it plays what is on screen), Check
  (once more through the correction, drawn green), Apply.

## Your phone as the microphone (27 Dec 2026)

Ilja: "use your phone as the microphone ... a QR code appears, and then it goes to the web app". Picked: a web page (PH1), the code in a small
window (PQ2), you press Measure for each spot, on the phone or here (PS1). **Not yet tried with a real phone.**

- Input menu, Your Phone: a code. The phone's camera opens a page, you allow the microphone, the window with the code goes by itself. The page
  shows the same spots, where to go next, Measure, Stop, Measure last spot again and Apply.
- The page has to be online, since phones allow a microphone only to https pages. Page and server: `phone/` (its README says how the sound is
  kept from everybody else). Without internet it can't work.
- What the phone hears arrives a tenth of a second at a time and an unknown while late. The sweep starts with the first piece
  (`roomsweep` with `"from":"phone"`, then `roomheard`), everything is held back until the first tick is found, and the rest goes on as with any
  microphone, the growing curve included.
- A page can ask a phone not to change its sound (no echo, noise or level control); not every phone does. So it is measured with pink noise.
- The line breaks in the middle: the measurement ends, says so, and nothing is kept.

## Which sound measures (27 Dec 2026)

Ilja asked whether other sounds, short bursts or a sound for each microphone would do better. Compared in three made-up rooms, 4 s each, equally high peaks, dB wrong in the bass (40 to 200 Hz) / from there to 12 kHz:

| Sound | Quiet room | Loud room | Microphone that evens its loudness out |
|---|---|---|---|
| Rising tone (sweep) | 0.0 / 0.0 | 2.1 / 0.2 | 8.6 / 1.5 |
| Pink noise | 0.1 / 0.0 | 4.4 / 0.4 | 0.5 / 0.3 |
| 8 short chirps | 0.5 / 0.0 | 2.3 / 0.2 | 0.9 / 0.3 |
| 8 clicks | 4.2 / 0.3 | 27.5 / 8.9 | 9.2 / 0.6 |
| 29 tone bursts | 0.4 / 4.1 | 10.3 / 5.4 | 1.5 / 3.7 |

So the sweep stays, and `Plan::noise` plays pink noise when the microphone changes its loudness by itself: the kinds with `sways` (phone, computer, headset), and any other whose second tick comes back more than 3 dB louder or softer than the first (`Spot::sway`). Then the window says so and measures again with noise (`RoomFix::noise`). Not tried with a real phone or laptop. Other programs' signals and all sources: Stan et al. https://orbi.uliege.be/handle/2268/34825 , Farina https://angelofarina.it/Public/papers/226-AES122.pdf , L-Acoustics https://www.l-acoustics.com/wp-content/uploads/2021/07/Measurement_quality_in_LF.pdf , SoundID https://www.sonarworks.com/blog/learn/what-are-the-pink-noise-and-swept-sine-measurement-options-in-soundid-reference . Noise in the bass with a fast sweep above it, for a moving phone, is patented (US 9736584): not used.

## Measuring (`native/dsp/al_roomfit.h`)

| What | Why |
|---|---|
| One sweep from each speaker in turn, 4 s, each octave equally long | A sweep puts all its energy into one tone at a time, and distortion ends up before the answer, where it is cut off and read as a number of its own (Farina 2000; REW's help) |
| 0.6 s of silence first | How loud the room is by itself, for each frequency; it is taken off and shown |
| A tick before and after | A USB microphone has a clock of its own. The ticks tell how far it runs apart (to about 0.01 ppm in the test) and the recording is stretched back; else left and right seem shifted |
| 0.6 s of echo counts in the bass, 4 ms in the highs | In the bass the ear hears the room ringing, in the highs it tells the speaker from the room (DRC's frequency-dependent window; Toole) |
| More passes add up, each weighing as much as it is clear | Twice as many are 3 dB less noise |

While it plays, `Live` follows the sweep with a narrow filter and gives each point as soon as the sweep has passed it. It is 3 to 4 dB rougher
than the finished curve, which takes its place at the end.

**Microphones** (`micKinds`): nine kinds with a typical curve and a range. Outside the range nothing is corrected. The curves are typical ones, not
measured. A measurement microphone with its maker's file is the best. **Shotgun** and others that hear one way: such a microphone hears
a + b cos(angle), so the sounds of two takes, at the speakers and away from them, add up to 2a from every side. Up to 500 Hz that sum counts, up
to 2 kHz the power of all takes, above it only the take at the speakers. In the made-up room the bass is then 0.8 dB off a microphone that
hears all round, against 5.2 dB with one take.

## Correcting (`native/dsp/al_roomsolve.h`)

1. **The spots are averaged by power**, spot 1 counting double when it is for one seat. Where noise covers a spot, it counts less.
2. **Below 80 Hz both speakers together.** There music is mono, and what they do to the room in common counts, not each alone.
3. **The mean is not certain.** Where the spots disagree, less is done. How closely the curve is followed is tried out: worked out from all
   spots but one, judged at that one, for each in turn. So it helps where nobody measured, not only at the spots.
4. **Peaks are cut (to -12 dB), holes hardly filled** (the kind of room says how much, 2 to 4 dB, only where they are wide and there at every
   spot). A hole is a wave cancelling itself: more power gives more of both, and only heats the speaker (Toole).
5. **Up to about 300 Hz closely, above it in broad strokes**, nearly alike left and right, so the stereo picture stays. Above a room's own
   range a microphone hears things the ear does not mind. In a hall that limit lies lower (`core/room_kinds.h`).
6. **Never below the speaker's own end.** It is looked for in the curve. A small box (its end above 55 Hz) gets 3 dB at most and what it can't
   play is kept from it.
7. **Bells, no delay.** Up to 18 for each speaker, matched ones (Vicanek 2016): the usual digital bell is up to 5 dB off near the top of the
   range, these 0.8 dB. A room's low resonances are minimum phase, so a bell that cuts a peak shortens its ringing too.
8. **Both speakers equally loud and at the same time at spot 1**, by a level and a delay. Not for a whole audience: a delay is right for one
   place and wrong for all others.
9. **Timing, off unless asked for.** A speaker's crossover turns the phase. What is the same at every spot and not explained by the curve is
   turned back above 150 Hz, by a filter of 40 ms. Everything is heard 25 ms later with it, so not for playing live. It is only used when
   it brings the sounds clearly closer and nothing is heard before the sound at any spot. Research finds such errors hard to hear above
   about 1 ms (Aalto University on group delay), so expect little.

**The end of the chain:** peaks are held under the safety ceiling by turning down a millisecond ahead. Until 1.867 loud music was bent
softly from -1.7 dB on whenever a correction was on; now what stays under the ceiling is not touched at all.

What it can't do: take the echo away. Nothing at the speakers can, for more than one spot.

## Numbers from the made-up rooms

A bare room of 4.1 by 3.4 m, five spots, judged at four places that were not measured: what booms there is 1.56 dB instead of 2.59 (above the
target, 40 to 300 Hz), all of it 2.53 dB off instead of 2.84. The rest are holes, which stay. Timing: 4.9 ms apart from 150 Hz to 1 kHz, 1.0 with the filter.

## Values that are proposals

`core/room_kinds.h` (19 kinds of rooms, their bass, slope and spots) comes from reading, not from measuring such rooms. The grades of a spot (good
from 28 dB over the noise, fair from 18) are ours.

## Sources

Farina, *Simultaneous measurement of impulse response and distortion with a swept-sine technique* (AES 2000). Sbragion, *DRC: Digital Room
Correction* (documentation). Toole, *Room calibration* (https://linkwitzlab.com/medien/Toole-Room%20calibration.pdf). Room EQ Wizard's help
(https://www.roomeqwizard.com/help/help_en-GB/html/gettingstarted.html). Brännmark and others, Uppsala, on correcting for several spots without
sound before the sound. Neely and Allen on what of a room can be undone. Bank on parallel filters and warped resolution. Vicanek, *Matched second
order digital filters* (2016). Olive on what listeners prefer. How Dirac Live, Sonarworks, ARC, GLM and Audyssey let one measure:
their manuals. Only the ideas were used: every line here is our own, GPL-3.0-or-later.

## Code and checks

`core/room_fix.*` (places, measuring, Apply), `core/room_kinds.h`, `core/room_window.cpp` (the window). Checks: `native/tests/roomfit_check.cpp`
(rooms made by arithmetic; a number from 1 to 7 runs one part), `tools/native-lab/np_room_check.py` (the engine over a cable),
`native/app/tests/room_test.cpp` (the whole app).
