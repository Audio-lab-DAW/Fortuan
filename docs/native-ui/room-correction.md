# Room correction

Ilja, 27 Dec 2026: "let's definitely add a room corrector feature where you can connect a microphone and start doing room correction
for the location that you're in or a venue", also in the normal version, "part of the live feature".

- **Where:** the Live menu, Settings > Arrange > Live, the menu Transport > Live, the command `room.correct`.
- **What it does:** Fortuan plays a quiet sweep of 6 s through both speakers and listens with the microphone chosen in Settings > Audio.
  One to five spots, then up to ten bells put right what is wrong at all of them. More at `native/dsp/al_roomfit.h`:
  peaks are cut down to -12 dB, holes are lifted by 4 dB at most and only where they are wide and there at every spot,
  nothing below the speakers' own end, half as much above 3 kHz.
- **Where it sits:** at the very end of what the device plays (`native/engine/mix/np_room.h`), behind every meter. Never in an export, a
  recording or the song. The level is turned down first by what the bells lift, and peaks are held under the safety limiter's ceiling again.
- **A place** belongs to the output it was measured on: on another output it rests. It rests with Bit-perfect, too. It stays on when Live goes off.
- Places are kept in `rooms.json` in the settings folder, with what was heard at every spot, so another target needs no new measurement.
- It never stops a song by itself: with the song playing it asks to stop it first.

Code: `core/room_fix.*` (places, measuring), `core/room_window.cpp` (the window). Checks: `native/tests/roomfit_check.cpp` (rooms made by
arithmetic), `tools/native-lab/np_room_check.py` (the engine over a cable), `native/app/tests/room_test.cpp` (the whole app).
Not yet tried in a real room.
