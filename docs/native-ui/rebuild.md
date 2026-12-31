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

## What is not there yet
- Drums played from the song's own hits.
- Closest preset per part, then synth settings and effect chains. The original patches cannot be promised: a finished
  song does not say which settings made it.
- Automation (volume and filter first).
- Live playing straight after the scan.

## How it gets better
`tests/rebuild_test.cpp` scores the command on a song whose real parts are known (tempo, downbeat, sections, bass notes,
kick hits) and renders the built project to check the samples. The floors in `kFloor` only ever go up. Add harder songs
as the command learns. `fortuan_native_rebuild_test --song F` runs a real file through it.
