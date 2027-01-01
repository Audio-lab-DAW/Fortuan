# Howl Guard

Open **Settings > Audio > Howl Guard**. Name the place and confirm that the selected output pair feeds speakers. The guard watches while a physical input is monitored through the main mix, including while transport is stopped. It clears when the song or audio route changes. Re-enable it at the same place to recall the frequencies stored with that song.

Howl detection starts at **120 Hz**. A narrow, pitch-stable tone has to match the main speaker signal and sustain a steady rise in dB across successive windows. The guard warns before cutting. It starts at −6 dB, deepens in 3 dB steps to at most −18 dB, and fades back to unity after the tone settles. A returning howl has to show fresh growth before it cuts again and extends the hold. A remembered frequency can shorten confirmation after a warning.

- **Freeze** keeps the current cut and pauses adaptation.
- **Undo** releases the cut and freezes adaptation until you resume.
- **Change log** lists events for this app session with the time, place, input, frequency and reason.
- Turn the mic away from the speaker, move the monitor, or lower gain when a warning appears.

While Howl Guard is on and a live input is monitored, the main stereo speaker output has a **−6 dBFS sample-peak ceiling**. It acts immediately, even before a warning or cut, and works with room correction on or off. Freeze and Undo keep the ceiling active. It applies to the stereo mix after listening effects, room correction and dropout repair, at the engine sample rate.

The audio callback applies the notch to a copy used for direct monitoring. Instrument and clip sources, instrument inputs and raw recording taps keep their own signal. The detector runs on the existing meter thread. Online protection pauses for recording, export, mix capture and test signals. The first stage covers the ordinary master speaker path. Dedicated speaker buses, network copies and Outboard paths are outside its scope.

`alhowlcheck` covers an acoustic loop, simulated flute, sine lead, Rhodes and tuned vocal swells, synth bleed into a vocal mic, the 120 Hz floor, notch response and the output ceiling.
