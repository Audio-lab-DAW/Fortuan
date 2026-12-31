# Rebuild Song from Audio (Ilja, 30 Dec 2026)

Settings > Developer > Rebuild Song from Audio. A WAV, FLAC or MP3 becomes a new project.

Ilja's goal: a finished song back as the project it came from, bit for bit, every part on its right device with
automation and effects, ready to play live, and better all the time.

## What the command builds today (native/app/rebuild/)
- One audio track per part. The parts come from Unmix when its models are on the computer, else from the built-in quick
  split (a rough one).
- A **Rest** track: the song minus all parts, in whole 24-bit steps. So the audio tracks add up to the file sample for
  sample, however good the split is. Exact at the file's own sample rate; at another rate it is resampled.
- Tempo, first downbeat on a bar line (silence in front where needed), sections on the timeline.
- Notes read from each part, on instrument tracks that are muted.
- **Drums on a device** (`drumKit`): every kind of hit cut out of the drum part onto a pad of the Drum kit, the hits as
  notes. The engine renders the kit, what it does not reproduce goes on a **Drum Leftover** track (floating point, and
  checked against a render of the whole song until no 24-bit sample differs), and the drum audio is muted. If that cannot
  be reached, the song stays on its audio. **Swap Drum Kit and Drum Audio** goes back and forth.

- **Closest preset** (`matchPresets`): one long note is cut out of each other part, every preset of the note track's
  instrument is played at that pitch and the nearest by the sample library's ear goes on the (muted) track. The match is
  rough: one note and 34 numbers.

## What is not there yet
- Better hit sorting for dense drums: on a real song with the quick split the kit reached under half.
- Matches judged on more than one note, then synth settings and effect chains. The original patches cannot be promised: a finished
  song does not say which settings made it.
- Automation (volume and filter first).
- Live playing straight after the scan.

## How it gets better
`tests/rebuild_test.cpp` scores the command on a song whose real parts are known (tempo, downbeat, sections, bass notes,
kick hits) and renders the built project to check the samples. The floors in `kFloor` only ever go up. Add harder songs
as the command learns. `fortuan_native_rebuild_test --song F` runs a real file through it.

## The Rebuild panel (Ilja, 30 Dec 2026, planned)
The exact rebuild stays untouched as the start. One panel, plugged into the whole framework: per part, choose how it is
split (one kit or a track per drum, say) and which device plays it, raise fidelity or rework the sound with a few sliders
and buttons, and go back to the original in one click. The choices are compared in the SDK picker. What the devices do not
reproduce stays on a visible leftover track, so devices plus leftover equal the file.
