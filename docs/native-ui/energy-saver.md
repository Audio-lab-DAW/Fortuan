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
| `energy.engineRest` | state only so far: `Energy::engineRests()` | |
| `energy.jobs` | state only so far: `Energy::jobsWait()` | |
| `energy.lowBattery` | switches the right column on | |
| `energy.sign` | the leaf; the same switch as Hide in its menu (`ui.hide.top.energy`) | |

`energy.now` is the line that tells the state. While it saves, the app always rests behind another app (8 a second); without it
that is the row "Rest when another app is in front", off as it comes. The user's own rows count too: the one that asks for less wins.

## Where it is

- `core/energy.h`: the class `Energy`, only logic, with its own clock. **A feature that costs energy asks this class**
  (`app.energy()`: `active()`, `strong()`, `engineRests()`, `jobsWait()`, ...), never the battery.
- `core/energy_app.cpp`: settings, power, leaf and notices in the app. `AppCore::applyRates()` hands out the rates.
- `Host::onBattery()`, `batteryPercent()`, `lowPower()` (platform.h); a change calls `AppCore::powerChanged()`. Mac and Windows send
  word. Linux does not (`powerAsked()`): the app reads `/sys/class/power_supply` when it comes to the front, when a row changes and
  every 30 s while Auto is on and the window is in front.
- Switches for drawing code: `ui::glassLook()` (may glass be blurred), `ui::plainLook` (no soft shadows), `ui::standing()` (a move that
  comes by itself stands still), `MeterView::cap`.

## The playhead stays smooth

The limit counts real pictures only. `AppCore::frameDue()` lets every refresh through while a line moves over the picture
(`Window::linesMove`). In between, `Window::prepare(..., hold)` runs the ticks and leaves layout and dirty areas waiting, and `draw()`
copies the last picture and lays the lines over it. While a view scrolls along with its playhead, line and picture move together,
so there both move 30 times a second (60 after an input). The touch boost needs no timer: the limit is worked out when a frame
is asked for.

## Test

`fortuan_native_energy_test --out DIR`: the logic, Linux's power files, the app with a pretended battery, the leaf, frames while a
song plays.
