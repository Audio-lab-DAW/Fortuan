# Fortuan on Fortuan OS: Outputs

One window for everything the computer plays through: a strip for each sound card, an equalizer for each, places, and DIM. Only on
Fortuan OS (`FORTUAN_SYSTEM`). Ilja's picks of 27 Dec 2026: OP1 LY1 EQ1 SP2 BA1 RI1 ME2 PL2 MB1 CA1 LV1 SY2, then FA1 IC2 HW1 MC1 RP3
RT2 NV1, and in words: words sound engineers use (feedback, notch filter), explanations only behind the question mark, Mute as an icon,
Equalizer and Room Correction one button each. Round three, 28 Dec: DI1 DW2 DO1 SW1 HE1, and in words: DIM much smaller.

## Who does what
- `native/app/os/outputs.*`: the model. `sound list` says which cards there are; volumes go out with `sound level`, mute with
  `sound quiet`. Nothing is asked on a timer: two watched folders say when a card comes or a volume key is pressed.
- `native/app/os/outputs_window.cpp`: the window, its switches, and Outputs in the top bar. `os/dim_button.h`: DIM.
- `tools/own-system/system/usr/lib/fortuan-system/sound`: the cards, and the way of each through the equalizer.
- `tools/own-system/programs/fortuan-eq.c`: the sound itself (32 bands, limiter, speaker split, dim, mono).
- `native/common/alsa.cpp`, `outName`: a card chosen by itself in Settings > Audio takes the same way, pair by pair.

## Rules
- DIM is -20 dB on every output, on the press down, not on the release: it is there for a sudden loud sound. Off is a whole click, and the
  sound fades up. Nothing may ever cover it, no message and no second window. It lives in memory: after a restart it is off.
- DIM stands only in the window, as high as the buttons beside it. While it is on, Outputs in the top bar is red, so that a closed window
  doesn't hide why everything is quiet. The command `os.dim` can have a key.
- An output only gets quieter than its card allows, never louder. The MacBook driver's own ceiling stays until the split between its
  tweeters and woofers has been heard to work there.
- A click beside a fader does not make it jump. A place keeps curves, not volumes: changing it can't be suddenly loud.
- While Live is on curves are locked, with a lock to open them. Faders, mute and DIM stay free.
- Feedback is looked for only while the window is open and a microphone goes through Fortuan: one tone that stands far above what is beside
  it for about a second, without overtones. Then one button cuts it with a notch filter (-12 dB, Q 14), at most 8 an output.
- What an output plays is read from a ring in memory (`programs/out-ring.h`), which exists only while the window is open.

- The web browser's sound is a source: its strip stands left of the outputs, behind a line, only while the browser runs. It is the same volume
  as the slider in the top bar (`os/web.*`), it can't be chosen, and it has no equalizer of its own: it goes through those of the outputs.

## Files
- `outputs.json` in the settings folder: places, points, notches. `data/eq/<card>`: what the equalizer reads. `fortuan.monitor` in the
  runtime folder: dim and mono.

## Not yet
- Bluetooth headphones have no strip. A card has one strip, also when it has several pairs.
- Not heard on a real MacBook: the split at 2.5 kHz, its headphone jack.

Checks: `os_test --only outputs`, `tools/own-system/test/eq_test.py`; in the virtual machine `start_test.py` looks at `sound list`.
