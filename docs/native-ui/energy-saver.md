# Energy saver

Ilja, 27 Dec 2026: everything runs at full speed always, unless Energy saver is on. Settings > Performance > Energy saver, off as it
comes: Off · Auto · On. It never changes sound, timing, recording or export.

- **Auto** saves while the computer runs on its battery, or while its own Low Power Mode / Energy saver is on. A desktop saves
  only in the second case.
- **The leaf** in the top bar is there while it saves. A click pauses it (full speed, the leaf is dim) until the computer is plugged
  in again; a second click goes on saving. Right-click: the three states, hide, move.
- **The notice** "Energy saver on: on battery" comes only when it changed by itself and stayed so for two seconds, never at start-up.

| Id (all on, except the mode) | What it does while saving | On battery under 20 % |
|---|---|---|
| `energy.mode` | off, auto, on | |
| `energy.frames` | 30 real pictures a second, 60 for 1.5 s after any input | 30 flat |
| `energy.meters` | levels, Mixer, histories, device pictures 15 a second | 10 |
| `energy.look` | no blurred glass, no soft shadows; the rest of the look stays | all of Lightest look |
| `energy.motion` | small moves that only decorate stand; fades and slides go on | same |
| `energy.engineRest` | the sound engine sleeps while the song stands and nothing sounds, see below | same |
| `energy.jobs` | background work nobody asked for just now waits, see below | same |
| `energy.lowBattery` | switches the right column on | at 10 %: a warning and a copy of every open song, see below |
| `energy.sign` | the leaf; the same switch as Hide in its menu (`ui.hide.top.energy`) | |

`energy.now` is the line that tells the state. While it saves, the app always rests behind another app (8 a second); without it
that is the row "Rest when another app is in front", off as it comes. The user's own rows count too: the one that asks for less wins.

## Where it is

- `core/energy.h`: the class `Energy`, only logic, with its own clock. **A feature that costs energy asks this class**
  (`app.energy()`: `active()`, `strong()`, `engineRests()`, `jobsWait()`, ...), never the battery.
- `core/energy_app.cpp`: settings, power, leaf and notices in the app. `AppCore::applyRates()` hands out the rates.
- `Host::onBattery()`, `batteryPercent()`, `lowPower()` (platform.h); a change calls `AppCore::powerChanged()`. Mac and Windows send
  word. Linux does not (`powerAsked()`): the app reads `/sys/class/power_supply` when it comes to the front, when a row changes and
  every 30 s while Auto is on (or On, with a battery and "Stronger under 20 %") and the window is in front.
- Switches for drawing code: `ui::glassLook()` (may glass be blurred), `ui::plainLook` (no soft shadows), `ui::standing()` (a move that
  comes by itself stands still), `MeterView::cap`.

## The engine rests when stopped

Before, the device's callback did its whole round while the song stood, and with a VST3 or CLAP plug-in in the song every plug-in track
was worked out, muted, all the time (task NB RL1: some plug-ins say "Audio processing disabled" otherwise). `AppCore::energyTurned()`
now tells the engine that it may rest (`song::Engine::rest`, `thal::setRest`; `{"cmd":"rest","on":true}`). The code is
`native/engine/thalamus/parts/rest.inc`:

- After five seconds without a sample that can be heard the callback gives silence and returns. The sound card stays open: nothing
  is closed, opened or asked, so there is no click, no device notice and no Bluetooth gap.
- Every callback first asks whether something is wanted (atomics only). The one that finds it does all its work, so Play, a key or a
  preview starts at the same sample as without the rest.
- It never rests while the song plays or stops, a track is armed, an input is open (monitored, measured, kept for "before Record"), a key is held
  or its tail rings, a preview, the reference, a test sound or a set list's change sounds, an export or another render runs, MIDI clock goes
  out, or a plug-in's window shows.
- Every command that may change something wakes it, and the five seconds start again. Commands that only read are in a list (`restReads`); a new
  one that the app sends at rest belongs there, else the engine never sleeps.
- Meters read silence. `engineLoad()` counts the sleeping callbacks too, so the CPU read-out falls to 0 %; the CPU box and the row say it.
- A plug-in's free-running LFO stands still meanwhile, as after any other pause its phase at the next Play is another one.

## Jobs wait for power

`Energy::jobsWait()` is asked where a piece of work starts, never in the middle of one; `energyTurned()` starts what waited. What the user
asks for (a scan, "Read again", "Take missing pictures", Check for updates, Export, stems, a training) never asks it.

| Job | Where it waits |
|---|---|
| Listening to new samples, for tags and for search by sound | `smp::Library::hold`, after the sample it is at |
| Download of the sound search's model at the start, when it is missing | `SamplesFeature::wake` |
| Look for new plug-ins after the start (not the very first one, which finds them all) | `AppCore::ScanClock` |
| Reading plug-ins' presets | `PresetKeeper::wake` |
| Plug-in list and makers' logos from the web | `PicKeeper::list` |
| Freezing heavy tracks in the background | `rest::AutoFreeze::wake` |
| Quiet look for a new version | `AppFrame::checkUpdatesQuietly` |

With the mode On they wait until it is switched off, plugged in or not.

## Warning at 10 %

`Energy::warns()`: on battery at 10 % or less, once a discharge (again after it was plugged in or rose above 15 %), also while the leaf
pauses the saver. `AppCore::energyCopy()` then copies every open song (`AppCore::backupSongs`) with what the app has already: unsaved work goes
into the autosave folder (File > Unsaved songs, and the next start brings it back), and a song with a file gets a backup of what it is now
beside those of its saves ("Open a backup…"; Settings > Project says how many are kept and where). Never the song's own file. While a song
plays or records the copy comes after Stop, because writing a big song and asking its plug-ins takes a moment.

## The playhead stays smooth

The limit counts real pictures only. `AppCore::frameDue()` lets every refresh through while a line moves over the picture
(`Window::linesMove`). In between, `Window::prepare(..., hold)` runs the ticks and leaves layout and dirty areas waiting, and `draw()`
copies the last picture and lays the lines over it. While a view scrolls along with its playhead, line and picture move together,
so there both move 30 times a second (60 after an input). The touch boost needs no timer: the limit is worked out when a frame
is asked for.

## Test

`fortuan_native_energy_test --out DIR`: the logic, Linux's power files, the app with a pretended battery, the leaf, the copies at 10 %, frames while a
song plays. The engine's rest: `alrestcheck` (sample by sample), `tools/native-lab/nb_rest_check.py` (with plug-ins),
`fortuan_native_sound_test` (the app and what wakes it, background freeze). Jobs: `fortuan_native_plugins_test`, `_samples_test`, `_frame_test`.
