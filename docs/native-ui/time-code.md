# Audio time code (LTC)

SMPTE linear time code, the time as a sound on a cable. Lighting desks, video players, tape machines, show controllers and other
DAWs follow it, and Fortuan follows theirs. Window: Transport menu > Audio Time Code (command `ltc.sync`).

## What it does
- **Send**: one output of the output device carries the song's time and nothing else. 23.976, 24, 25, 29.97, 29.97 drop and 30
  frames a second; level -40 to 0 dBFS (-12 as it comes); the time at the song's start; a delay in ms.
- **Follow**: one input of the input device in Settings > Audio. Three frames in a row lock it. The song goes to that place and
  plays; a jump in the time code moves the song; when the signal is gone for longer than the freewheel time (500 ms) the song
  stops. A Stop pressed by hand holds until the time code ends and starts again. The frame rate is read from the signal.
- **Drift**: two machines' clocks never agree. Within 250 ms the engine takes up the difference a sample or two a block (the same
  way it follows Ableton Link), so nothing clicks. More than 80 ms apart for longer, the app jumps.
- The time code is made on the card's thread, around the dropout shield: a late block does not break it. It passes no fader,
  limiter or room correction, and leaves in step with what is heard of the song.

## Where
| | |
|---|---|
| `native/engine/mix/np_ltc.h` | the signal: generator, reader, chase |
| `native/engine/thalamus/parts/ltc.inc` | out, in and drift in the engine |
| `native/app/rest/ltc_sync.cpp` | the window, its settings, start / stop / jump |

## Checks
- `alltccheck` (`native/tests/ltc_check.cpp`): all rates at 44.1, 48 and 96 kHz read back, quiet, reversed polarity, noise; in the
  engine the sent time code stands under the song's sound to the sample, and a song 30 ms behind time code from a clock 100 ppm
  fast is within 0.4 ms after a minute.
- 31 Dec 2026, by hand: the libltc library (the usual open implementation) read every rate we send, and our reader read its.
- `fortuan_native_ngp8_test`: times as text, the window, start, stop and hand stop.

## Not tried
A real cable between two devices, and real gear. Other sound cards beside the main one carry no time code. No reading of tape
played backwards or at shuttle speed, and no user bits.
