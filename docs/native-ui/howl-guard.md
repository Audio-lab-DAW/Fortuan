# Howl Guard

Open **Settings > Audio > Howl Guard**. Name the place and confirm that the selected output pair feeds speakers. The guard watches while a physical input is monitored through the main mix, including while transport is stopped. It clears when the song or audio route changes. Re-enable it at the same place to recall the frequencies stored with that song.

A narrow, growing tone in the input has to match the master speaker signal across successive windows. The guard warns before cutting. It starts at −6 dB, deepens in 3 dB steps to at most −18 dB, and fades back to unity after the tone settles. A returning tone extends the hold. A remembered frequency can shorten the confirmation after a warning.

- **Freeze** keeps the current cut and pauses adaptation.
- **Undo** releases the cut and freezes adaptation until you resume.
- **Change log** lists events for this app session with the time, place, input, frequency and reason.
- Turn the mic away from the speaker, move the monitor, or lower gain when a warning appears.

The audio callback filters a copy used for direct monitoring. Instrument and clip sources, instrument inputs and raw recording taps keep their own signal. The detector runs on the existing meter thread. Online protection pauses for recording, export, mix capture and test signals. The first stage covers the ordinary master speaker path. Dedicated speaker buses, network copies and Outboard paths are outside its scope.

`alhowlcheck` simulates an acoustic loop and checks warning, cut, release, recurrences, held notes and notch response.
