# Smart loop

Ilja, 30 Dec 2026: one key gives the best loop near the playhead, without a gap that can be heard.

## Using it

- **L** and the loop button: off to on takes the best bars at the playhead; on to off as before. The playhead never jumps: the
  song plays on to the loop's end and goes round there. A loop drawn by hand comes back while the playhead is in it. The loop of an open
  clip and Live are left alone.
- **Alt+Shift+L** (`loop.smartNext`): the next best loop.
- The tutorial "Loops and their keys" (`lm.loops`, ? > Tutorials) goes through all of this by hand.
- A click outside a loop that L made turns it off, so the song is not caught when it comes past. A loop drawn by hand stays on.
- The pointer on the loop button, or on a length in its menu, shows in the ruler what would be looped.
- Right-click on the button: Loop at playhead on / off, Wait for right moment on / off, length (best fit, 1, 2, 4, 8, 16 bars), next best,
  half, twice, back to the drawn loop, keep. The first three are also in Settings > Arrange > Loop (`arrange.loopAt`,
  `arrange.loopStart`, `arrange.loopLength`).
- Off "Wait for right moment": the loop's end is the next beat, so the bars just heard come again at once.
- An end in the hand: marks at the real lengths (1, 2, 4, 8, 16, 32 bars). Green and filled = not heard, yellow outline = soft,
  grey = heard, star = the best. The end goes onto a mark that is close; Shift or Alt = no pull.

## How it chooses (`native/app/song/smart_loop.{h,cpp}`)

- `SeamEar` reads the tracks that are heard, in steps of 1/16: notes begun and held, level and hits of recordings
  (`PeakLevels`), and the twelve notes heard in them (`pitchesOf`, measured on the thread that measures the waves' colours).
- `alike(a, b)`: the bar behind the start against the bar behind the end, and the bar before each; the better of the two counts most, since either makes the turn a step the song makes itself. A track that is silent in the loop does not count. `cut(a, b)`: notes held over one end only.
- `smartLoops` takes off for lengths other than four bars, a border of two song parts inside, the silence behind the song, and little time
  left before the end; whole phrases, counted from the song's part, get a little more.
- `polish`: a hit up to 40 ms before the line moves both ends in front of it. Where only recordings play and they run
  beside the grid, the end moves to where the start comes again (up to a quarter beat).
- The second `smartLoops` does the same for one sound at a known tempo.
- The seam itself is the engine's: thalamus.md, "The loop's seam".

What others do: Serato snaps an automatic loop to the nearest beat and VirtualDJ's Smart Loop shifts the points until the seam closes;
Live and Bitwig have a key that loops the selection.

Test: `fortuan_native_smart_loop_test`.
