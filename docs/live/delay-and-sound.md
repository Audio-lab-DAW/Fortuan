# J4 · Live delay and sound

The **Live delay and sound** GitHub check runs on native changes to pull requests and main. It builds `allivedelaycheck` and runs it against the fixed stereo references in `native/tests/fixtures/live`. It also runs `alvoicecheck` for the wet presets, tuning and character sound.

| Measurement | Expected result |
| --- | --- |
| Shapeshift hit at a callback boundary, loop and device both at 48 kHz | The first frame of the next callback contains sound in both channels for all three hits. |
| Null output buffer at 48 kHz | Fixed stays at 256 frames. Automatic switches from 256 to 128 when pads become visible, restores 256 when they are hidden and idle, and stays at 128 while the deck is active. |
| Voice Effects grain delay in Low, Normal and High ranges | Reported and rendered delay in frames at 44.1 kHz is 1357 / 1038 / 630, at 48 kHz is 1477 / 1129 / 686, and at 96 kHz is 2954 / 2259 / 1371. |
| Voice Effects Low delay | Reports 4 ms rounded to whole frames and the dry alignment matches at all three sample rates. Tested with correction, characters, harmony, a learned phrase and octave limits. One note and pitch or formant shifts beyond an octave still use the grain delay. |
| Wet Low delay | At 48 kHz the first response to an isolated unvoiced transient is within three frames of 216 frames in both the correction and character paths. The pitch-shifting taps move during voiced sound, so their wet onset and the 4 ms compensation measure different things. |

The sound comparison checks all frames at their original positions in each channel. Both RMS level and the largest absolute residual after subtracting the reference must pass, within 0.02 dB and 0.000002 of full scale, respectively.

| Stereo reference at 48 kHz | Frames | Reference RMS (L / R) |
| --- | ---: | --- |
| `voice.wav`, two synthetic vowels through Natural with Low delay | 20480 | −16.7323 / −16.7323 dBFS |
| `pads.wav`, three synthetic stereo hits | 2816 | −24.3278 / −27.1516 dBFS |

The references are 32-bit float WAVs prepared from the expected response. The Natural voice passes the input through 192 frames late. The pad reference places each source slice at its hit frame, with a 24-frame attack fade at 48 kHz. CI reads these files as given. Any change that weakens a limit or updates a reference must record the old and new measurements and the reason in the change.

The pad check calls the output callback directly and exercises the buffer policy with a null device. It leaves out controller scanning, driver scheduling, microphone and speaker round-trip time, and real-device buffer negotiation. It checks matching pad and device rates. The voice reference covers Natural, while the separate preset checks exercise the wet Voice Effects paths.

J4 uses the Voice Effects engine from PR #1976 and Shapeshift's automatic buffer support from PR #2055. The local Mac gate held the build, so the numbers above are reference values and expected behavior. Execution and null residuals await GitHub CI.
