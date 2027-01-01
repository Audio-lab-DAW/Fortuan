# One clock for Shapeshift and Voice Effects

J2. When transport rolls, effects follow the project tempo map and song position.
When transport stops and Shapeshift plays, tempo-synced effects and Sing it once
use the deck's beat and tempo. A deck stop returns them to the stopped project
context. The deck beat continues across rounds, as it does on the pad display.

The deck supplies beat, BPM, steady-clock time and rolling state at the first
output sample of the callback, before device latency. Stopped graph quanta
advance that clock estimate by their sample offset in the callback. At a
different device rate, the deck accounts for the source frames already prepared
by its resampler. A transport quantum uses its exact song position and tempo
and records when the quantum was rendered. Both snapshots stay on the
rendering thread. There is no clock handoff queue or lock.

The transport still owns clips, ARA playback, arrangement automation, recording
and export. Pad audio is still mixed at its existing listening point.

## Checks

- The graph check covers transport priority, quantum offsets and the stopped
  fallback. The Voice Effects check uses a synthetic vowel to verify which learned
  note is selected at 90 BPM and the return to scale correction when pads stop.
- The Shapeshift check compares clocked and ordinary pad samples exactly at
  44.1 kHz and 48 kHz. It also checks beat zero, progression and stop.
- J4's baseline lives in [PR #2060](https://github.com/Fortuan421/Fortuan/pull/2060).
  Its pad-to-sound, buffer and reference comparisons are separate from these
  clock checks. Physical pad and microphone timing and listening still need
  a check on a sound card.

The framework map and wording checks passed locally. The Mac build gate
returned exit 75 with 36% free memory against its 45% threshold. The C++ checks
and J4 comparisons await GitHub CI.
