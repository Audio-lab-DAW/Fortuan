# libthalamus: 421Thalamus as a library (C++ stage 1, task NUI1)

Plan: "Fortuan: plan for moving the whole DAW to C++" (stage 1). Goal: the native app links the engine in-process; alengine,
the helper program the Electron app runs, becomes a thin program over the same library. No behaviour change.

## Files

| File | What |
|---|---|
| `native/engine/thalamus/thalamus.h` | the public API (namespace `thal`) |
| `native/engine/thalamus/engine.cpp` | the library's one translation unit: the protocol notes, the includes, the parts in order, then the API |
| `native/engine/thalamus/parts/*.inc` | the engine's code, cut at its own section comments (below); not compiled alone |
| `native/engine/alengine_main.cpp` | alengine: stdin line reader with the `ping` fast path, the parent watch, the 1.5 s shutdown guard, `main` |
| `native/tests/thal_play.cpp` | `thaltest`: a song played through the library in-process |
| `tools/native-lab/thal_lib_check.py` | the check (in `ci_local.sh`): thaltest plays and exports; its export = alengine's, byte for byte; `--base OLD` also compares an alengine built before |
| `tools/edits/nui1/split_engine.py` | the script that made the split from `engine_main.cpp` (kept for the record; the old file is gone) |

CMake: `thalamus` is a static library (Windows: `thalamus` with WASAPI and `thalamus_null`). Programs link it with
`al_link_thalamus(<target> <lib>)`, a whole-archive link: instruments and devices register themselves from static objects
that nothing names, and a plain archive link drops them (every instrument then comes back as "left out").

## The parts (in order; one translation unit, so the machine code is the old one)

| Part | Holds |
|---|---|
| `out.inc` | the writer thread and `say()`; the sink (`thal::setSink`, default stdout) |
| `selftest.inc` | the checks that need no sound card |
| `state.inc` | `struct Eng` (the engine's state, one `E`), knobs applied on the audio thread |
| `values.inc` | value engine: parameter table (VE3), value report (VE8) |
| `clips_live.inc` | clip launcher, live notes and MPE, slow-block notes |
| `rest.inc` | Energy saver: when the engine sleeps and what wakes it (docs/native-ui/energy-saver.md) |
| `render.inc` | monitoring, standing render (OVS), `renderProject`, the device callback |
| `meters.inc` | analysis taps, the meter thread |
| `twobuf.inc` | the playback path's thread (H26), workgroups, `quiesce`, live knobs (`params`) |
| `modgraph.inc` | modulation graph and automation (VE7) |
| `scene.inc` | seamless reload (SM) and `loadProject` |
| `bounce.inc` | export |
| `socket.inc` | the page's sound socket / pipe (Electron's web-engine path) |
| `device_args.inc` | formats, volume ceiling, `numArg` |
| `record.inc` | recording, input, monitoring commands, Capture buffer |
| `early.inc` | the last seconds of the armed inputs (`early`, `mix/early_ring.h`): put before a take, or kept as files |
| `difference.inc` | hearing one effect's output minus its input (`difference`, `core/difference.h`) in place of the song |
| `levels.inc` | the level at each device of the one track in sight (`levels`): peak out, energy in and out, in the meter frames (`dl`) |
| `status.inc` | two-buffer status, costs, `statusJson` |
| `device.inc` | open/close the output, format worker, pending output, device watcher |
| `commands.inc` | `ping`, `play`/`stop`/`loop`/`status` bodies shared with the API, start, the command dispatch (`commandLine`, every `{"cmd":..}`), shutdown, the ready line with the engine's version |

## API (thalamus.h)

- Lines: `setSink(line, flush)`, `say(line)`. Every answer and event is the same JSON line alengine prints.
- Life: `scannerChild` (VST3 scan child), `init(argv0)`, `hostMain(body)` (Mac: main thread runs plug-in windows), `start`,
  `command(line)` (false after quit), `pingLine(line)` (any thread), `shutdown`, `selftest`, `devicesLine`.
- Typed: `loadProject`, `openOutput`, `closeOutput`, `play`, `stop`, `loop`, `status`, `setParam(gen, handle, base, raw)`,
  `position()` (atomics: playing, frame, heard frame, rate, frames per beat).

## Still to do in stage 1 (next tasks)

1. Parts into real translation units with an internal header (`engine_internal.h`), `E` behind it; then the dispatcher
   (`commandLine`) moves out of the library into a protocol layer that alengine and tests use, and the library keeps typed calls only.
2. Typed API for the rest: meter / playhead / value rings read without JSON (today meters arrive as lines through the sink),
   jobs (`ajob`), the VST3 host calls, bounce, record, the modulation graph.
3. The engine state as an object (`thal::Engine`) instead of the one global, so a test can make two.
4. Bit checks each step: `thal_lib_check.py --base <alengine from main>`, `nb_graph_check`, `ve_same_check`, `nb_export_check`.

## Look-ahead in the app (task SPB, 22 Dec 2026)

- `ThalEngine::load` switches `twobuf` on (40 ms) once, before the first song. `FN_LOOKAHEAD_MS=0` starts the app without it, another
  number sets the depth: for measurements only.
- Live tracks (rendered in the sound card's own buffer): the selected track, the armed one, the open piano roll's, and those a controller
  armed or picked. `ArrangeScreen::syncLiveTracks` collects them; it is cheap and runs with the meters, at Play and at each selection.
  The list is sent only when it changed. A key on any other track takes that track live by itself (the first key waits up to 40 ms);
  4 s after the last key it goes back.
- The queue holds at least two device buffers, so card buffers near or above 40 ms (2048 frames) do not run it dry.
- A clip launch (`clips` with `at`) is swapped in at its point, not at once: the old clips play until there. When the look-ahead has
  already passed the point, notes that began since then start late instead of missing (up to 150 ms).
- Exports never use look-ahead.
- Checks: `tools/native-lab/nb_twobuf_check.py`, `nb_launch_check.py`, `fortuan_native_play_test`.

## Edits without a full reload (task W2-C, 22 Dec 2026)

- The app hands the scene over as a value (`Song::sceneLive`, `Engine::loadScene`, `thal::applyScene`): no text, no scene file. Tracks an
  edit left alone are the same pointers as before, so only changed ones are converted and compared.
- `applyScene` (parts/edit.inc) compares with the scene that plays (`E.doc`) and takes the cheapest way; the answer names it (`way`):
  `none`; `values` (levels, pans, sends, numbers of devices and instruments, as live values); `clips` (a clip swap at the next quantum);
  `part` (a new graph that holds stand-ins for everything unchanged, `KeptDevice` / `KeptInstrument`; the playing devices, instruments,
  tails and notes move over in the swap); `whole` (another song, tempo, rate or folder).
- Values that reached the sound by `params`, `pv` or `setParam` since the last scene are marked in `E.dirty` and sent again by the next edit,
  so an undo always lands on the scene's own value.
- Stopped, a device whose numbers changed is made again; playing, it gets live values. The `project` command still loads the whole song.
- Something new in the scene that a device or track reads must be part of `sceneDevSig` / `sceneEq` (mix/scene_load.h) or of `editFx`,
  or an edit of it is taken for no change. A field nobody knows makes that track a `part`.
- Checks: `tools/native-lab/nb_edit_check.py` (sample for sample, random edits), `nb_seamless_check.py`, `fortuan_native_edits_test`
  (B1 Heavy, 64 tracks, before -> after: volume 115 to 203 ms -> 1 ms, a device added 50 ms, the window's own part 46 to 70 ms -> 5 ms).

## The automatic background freeze (22 Dec 2026)

- Setting `performance.freeze` (off by default). `rest/autofreeze.*` only decides when: 4 seconds after the last Stop, edit or selection
  (`ArrangeScreen::onSettle`), never while something plays, records or loads. `parts/freeze.inc` does the work: the `freeze` command is one step,
  the most expensive track above 3 % of a core first, one recording at a time on a low-priority thread that gives up for Play or an edit (`bounceYield`).
- The graph does not change. The node keeps its instrument and devices and `renderNode` reads the recording (`FrzTake`) in their place, before
  the delay compensation and the fader. So latency, sends, fader, pan, meters and mixer automation are untouched, and going back needs no swap.
- Back at once (`frzThaw` now, a 30 ms crossfade): a knob, a key, a clip change, new automation on the track. Back unheard (warm: rendered under the
  recording until the sounding notes ended and 3 s more): selected, armed, open in an editor, the switch off. An edit elsewhere leaves it frozen (`frzCarry`).
- With a loop the recording also holds the loop's second pass, so tails ring from the end into the start. Another loop plays the straight part
  until the next quiet moment.
- Not frozen: plug-ins, tracks that listen to another track or an input, modulated instruments or devices, slides and pressure lanes, tracks that never
  fall silent, more than 768 MB of recordings together. `{"cmd":"freeze","state":true}` says why for each track.
- A recording is known by its signature (track without fader and pan, its lanes, tempo, rate, loop, the sound files' size and date), so an undo
  finds the old one again. The files are in `<temp>/fortuan-render/freeze`, 2 GB at most, and go when the switch goes off. Something new that
  changes a track's sound and is not in the scene must go into `frzIds`; new per-node state for it into `frzCarry`.
- Known: after Stop a frozen track's echoes do not ring on, Play in the middle of a long note sounds that note (as with freeze by hand), and the
  gain-reduction pictures of a frozen track stand still. It saves processor time, not memory.
- Checks: `tools/native-lab/nb_autofreeze_check.py`, the last part of `fortuan_native_sound_test`.

## Meters and moving knobs without text (task W2-C, 22 Dec 2026)

- `thal::setMeters(sink)` before `start()`: the meter thread hands over a `thal::MeterFrame` (levels, scopes, samples, spectra, device
  reports) and writes no `{"ev":"meters"}` line. Without a sink (alengine, the tests) the line comes from the same numbers. A new thing in
  the meters goes into both. The value report (`pvsub`) exists only in the line: the app does not read it.
- The measuring devices (Loudness, Meter, Spectrum, Tuner; 24 Dec 2026) come as `MeterFrame::taps`: Loudness and Meter one reading per
  100 ms, always; the samples only of the devices named by `{"cmd":"tap","want":"a,b"}` (those whose picture shows). `{"cmd":"tap","id":"a"}`
  starts a device's integrated values again, `"id":"*"` all of them (another song). In the text line every device's samples still come.
- Moving values: `ThalEngine::params` leaves them for the engine thread and returns; what piles up while the engine is busy goes over in one
  `thal::setValues`. The UI thread takes no engine lock for knobs, scopes, spectra or the loudness reset any more.
- Measured (Linux, B1): meter thread 209 -> 114 us a tick at 24 tracks, 311 -> 166 at 64, and the app no longer parses the text; a fader
  moved during an edit costs the window 0.03 ms at most.

## Lowest latency while you play or sing (24 Dec 2026, alengine 1.76)

Ilja: "so the user always has the best latency", and "our own devices and effects don't introduce latency, like Ableton". Setting
`audio.lowMonitor` ("Reduced latency when monitoring", Settings > Audio, on as it comes; command `mx.dualPath`). Three parts:

- **The played track waits for nobody.** `Engine::liveTracks(ids, armed)` sends `{"cmd":"played","ids","now","on"}`: ids = may be played (selected,
  armed, open in the note editor), now = armed. A track in it, or one that listens to an input, skips the wait of delay compensation from its first
  key (or at once when armed). Its own clips, note effects and song-clocked devices then run `BusNode::lowShift` behind the graph, so
  nothing in the song moves. `mix/bus_graph.h` (lowSkip ... lowStep). Exports never do this. Check: `nb_played_check.py`.
- **A small buffer meanwhile.** `thalamus/parts/low_buffer.inc`: with the buffer on Automatic, 128 frames while a track is armed, listens or was
  played in the last ten minutes; changed only while the song stands. Not on Bluetooth or AirPlay. Three dropouts give the next larger size
  for the session. `running` says `lowBuffer`. The input keeps less in hand then, too (`lowMargin`). Check: `nb_lowbuffer_check.py`.
- **Own devices have no delay as they come.** Compressor, OTT, Multiband Dynamics and Transient Shaper look ahead only when `look` is turned up
  (`core/look_ahead.h`; presets leave it alone); the devices that worked on a grid (Timeless delay, Convolution Reverb, user devices) run the graph's whole blocks. A
  new one is saved with `look` 0. One without `look` is from a song made before 24 Dec 2026 and keeps the wait it always had (6 ms, Multiband 6.2,
  Transient Shaper 2), in the engine and on its dial (`devices/song_link.cpp`), so old songs sound as they did. Check: `nb_oldlook_check.py`.
  Without look-ahead OTT holds back a hit's lift and its bands' own gain at once (dev_mb.h), so a hit leaves it no louder than it came in. A new device
  must not add a delay at its start settings; one that has to must say so in `lookAhead()`. `alrender latency devices/catalog.json` lists them all.
  Left on 24 Dec: Limiter, Vocoder, Pitch & Formant, Pitch Correction, Resonance Suppressor, Voice, Synapse, the Fractal effect. The Frequency
  Shifter's shifted sound is 31 frames late beside its own dry sound; that is part of its sound and not declared.

**Skip slow effects while you play** (31 Dec 2026, `audio.skipSlow`: Off as it comes, over 3, 6 or 12 ms; `{"cmd":"played","slow":ms}`).
The setting above only stops a played track waiting for others; its own slow effects still delayed it. With a limit, an effect that would take
the track's effects over it is left out while the track is played (`BusGraph::slowSkip` / `markSlow`, `ChainSlot::skip`): it goes on running, what
went in goes past it, faded over one block. The track's clips run that much further behind (`lowShift`), so the song stays in time. Its own
effects only: not the instrument, not a group or the Master. Never in an export. Check: `nb_played_check.py` 5b.

Where this comes from (checked 31 Dec 2026): Logic's Low Latency Mode routes round plug-ins over a chosen limit
(https://support.apple.com/en-mo/105040); Cubase's Constrain Delay Compensation turns plug-ins off on armed, instrument, group and output
channels (https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/vst_instruments/vst_instruments_constrain_delay_compensation_c.html);
Live's Reduced Latency When Monitoring leaves the track's own, group and Main delay in place (https://help.ableton.com/hc/en-us/articles/209072249).

**Where the delay shows.** `{"cmd":"lat"}` gives every device's delay in frames; `Engine::askLatencies` asks when the pointer comes over a device (at
most twice a second), and `View::tipFirst` puts "3.0 ms delay (144 samples)" above the tip of a device's name strip, of the track's name in the
Devices panel (the whole track; for the Master its effects), and into the hint line over an effect in the Mixer.

## The loop's seam, and what leaves late (27 Dec 2026, alengine 1.94)

- **Quanta stay whole.** The ordinary loop goes round by the clock of Live with parts (`mix/part_clock.h`, `PartNow::loop`): in the quantum
  that meets the loop's end every track plays the old place up to that frame and the new one from there on (`BusGraph::partNode`,
  `partSeam`, `frzRead`). Before, that quantum was cut short, and whatever was on its way through a late device, an echo or a delay line
  lost up to 127 frames in every round: a click as loud as the sound, at nearly every tempo. There is one mechanism now, not two.
- A recording cut by the loop's end is taken down over `CUT_SOFT` frames, but not where its two ends meet by themselves (`edgeStep`).
- **The lead** (`BusGraph::sourceDelay`): how much later than the graph renders it a beat leaves the engine. It holds the Master's own
  devices too (`masterLat`), so an export starts on its first frame and loses nothing at its end, and the playhead and a take are right.
- The metronome and the count-in wait for the lead (`ClickVoices` in `mix/pw_click.h`, for both).
- Slides and pressure lanes get the song's beat as the instrument itself does (`songBeat`).
- Check: `nb_loopseam_check.py`.

## What belongs together is connected (27 Dec 2026, alengine 1.95)

- **Who listens to whom** stands in one place, `mix/ears.h` (`Ears`): the sidechain keys and the followed notes of every device of a chain,
  also the ones inside a Rack or Serpent's loop (`Processor::inner`), each with its own delay line, so a key arrives with the sound it
  meets. The tracks and the Master use the same code (`BusGraph::listen`).
- **Inside a Rack** a level, M, S, a knob, a macro and the notes the scene works out are live values (`rackSig`); only another device, another
  chain or another file builds the Rack anew. A macro writes numbers and allocates nothing on the audio thread.
- **"Plays on" and Chance**: the scene writes ratchets out and leaves the decision open (`kOpen` in `model/scene.h`: `ch`, `cd` and the dice
  `cr`); the engine decides when the note comes (`NoteEv::plays`), by the round of the loop, the part or the held track (`BusNode::round`).
  The same song plays the same every time, an export plays round one. A track with such notes is not recorded in the background.
- **The Volume Shaper** that follows a track's notes starts on the notes that sound: ratchets repeat it, and a note with Chance or "Plays on"
  starts it only in the rounds it plays in (`NoteChance`, `core/chance.h`; `noteStartsOf`, `model/scene.h`; alengine 1.98).
- **Canon and Answer** read another melody (`cn`, `canonNotes` in `model/scene.h`) with its Chance and "Plays on" beside the notes (`lk`), and
  play each note only in its rounds (alengine 1.99). A track with such an effect is not recorded in the background either (`frzRounds`).
- **Chord** makes its chord of every note, also of one with a slide or pressure: those then play without their slide, as behind any device
  that changes the notes. Without such a device up to eight of them sound at once, each on an instrument of its own.
- **A muted VCA** silences its tracks' sends from before the fader too (`hush`), as the tracks' own Mute does.
- **Note devices** are listed once: `native/common/note_devices.h`.
- **Mute and Solo**: a track silent by them carries `"hush": true` when it has a pre-fader send, and that send is silent too, also in stems. With
  only the fader down the send goes on.
- **High quality everywhere** is one setting of the song (`sq`); every effect follows it, on the Master, in Racks and added later.
- **Clip FX** take a device's own `lookAhead()` out of what they render; there is no second list of latencies.
  They know the song's key, chords, notes and quality as a track's effects do (`Builder::clipKnobs`, `ClipModel::renderJob`): what is
  counted in song beats is told from the clip's start, so a clip whose effect follows the chords is rendered again when it moves.
- **Stems** hold every track that can sound, also without clips (`soundsWithoutClips`).
- Check: `nb_connect_check.py`.

## Changes while the song plays, and what is heard on the way out (27 Dec 2026, alengine 1.96)

- **Switching, adding and taking out an effect** fades (`ChainSlot::Join`, 20 ms). Going in: its input opens over 10 ms, the dry sound is
  heard until the device's own has come through its `lookAhead()`, then the one fades into the other. Going out: the old device stays in
  `Chain::leavers`, where it stood, until it has faded. `stFades` (`parts/scene.inc`) finds what came and went between two graphs.
- **What changes at once has no step** (`mix/seam.h`, alengine 1.98): a moved device, a plug-in switched, another instrument, a track, group or
  send that comes or goes, a clip moved, cut or taken away under the playhead. `stSeams` (`parts/scene.inc`) arms it where an edit changed
  something: in front of a track's devices, behind them, and the same two places on the Master. The new sound is there from the first frame;
  what the old one stood higher fades over 10 ms, the bend over 64 frames. Where the two meet by themselves
  nothing is added: neither a step nor a kink sharper than the eight frames on each side (`seamMeets`). Clips are compared exactly (`clipsStep`).
  An edit right after another one takes along what the first still fades.
  With the song stopped the same holds while a key or the input sounds, for the tracks that are rendered then (alengine 1.99).
- **The safety limiter** (`mix/np_listen.h`, on by default, only what you hear, never an export) turns both sides down together within 0.5 ms,
  holds for 15 ms, comes back in about 0.2 s, and bends only the last 4.5 % under the ceiling. No look-ahead: it was tried (1 ms) and was
  worse at a kick's start, and it would make playing live later. Held tone at 0 dB: 2.5 % distortion before, none now.
- **Stretching** has one entry for the arrangement, Clip FX, the Pitch tool, Remove silence and the Spectrum window: `jobs/aj_stretch.h`. A clip
  with settings of its own keeps Complex, Tones, Texture and the found hits of Beats. Re-Pitch and the previews read with the windowed sinc
  of `dsp/al_sincread.h`.
- **Plug-ins** are told the time signature, the bar's first beat, its number and the loop (`core/bars.h`; the scene's `"sigs": [[beat, n, d], ...]`,
  left out in plain 4/4).
- Checks: `nb_switch_check.py`, `nb_seam_check.py`, `np_ceil_check.py`, `nb_plugtime_check.py` (needs the plug-in kit).

## When a sound has ended (27 Dec 2026, alengine 1.97)

- **Numbers too small to hear count as zero** (`NodeFloatState`, `core/device.h`) in every track, Rack, group and the Master. An echo or a
  filter dies away for ever, and an Intel or AMD processor needs many times longer for such tiny numbers. All 4,390 presets were measured
  through 12 seconds of silence: 125 cost over 5 ms a second less now, the worst (Diffraction, "Hats, zing") 7 ms instead of 208. Apple's
  processors never had the slowdown. The bus comparison (`run_bus.py`) shows the same bits as before wherever sound is.
- **A device rests** 3 seconds after its input and its output are under -120 dB (`WorkletShell::quiet`; -140 dB before). One with a long tail says so
  in `tailSleepSec()`; one with a clock of its own moves it on in `woke(frames)`.
- A new device never sets the processor's mode itself.
