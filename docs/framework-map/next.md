# The framework: what comes next

Ilja wants the inside of Fortuan to get better round after round, with research, ideas and their picks. This list is where a next
session starts. Ilja picks in the Framework Lab (https://claude.ai/artifact/GLehow1n3Y4n5APRsHxxsc; its files are in the project
folder `framework-lab/`, picks in its database, `lab/picks`): build what is picked, add new rounds behind the open one, at least two.

The order that everything follows: what is played goes to the engine first, the sound card second, the song and the screen last.

## Done
- MIDI notes, bends, wheels, pressure, MPE, Push 1 and Launchpad pads: on the MIDI thread (`ctl/direct.*`).
- Computer keys: on a thread that only reads the keyboard (`keyboard/quick_keys.*`).
- Push arpeggiator and strums: handed over 40 ms ahead, placed by the engine.
- Dials, faders, pans and sends: a slot per value (`engine/thalamus/parts/slots.inc`), from the hand into the sound that plays without
  waiting for a load; the song that is being made gets the newer values in the same hand-over. Checks: `alslotcheck`,
  `fortuan_native_play_test --dials`. Tracks rendered ahead (Dual buffer) still sound about 40 ms after the dial.
- A song edited while it plays: the new version takes over in 0.07 ms (0.14 at most, 120 times measured on Linux, 5 tracks, blocks of
  128 and 64), without a gap. A single pointer swap would gain nothing.

## Next, in this order
1. Measure computer keys on a real Mac, Windows and Fortuan OS computer: `quickKeys().first` counts the presses that came the short way,
   `late` the ones that the window had first. If the Mac's stays 0, the way left is Input Monitoring, a permission: ask Ilja first.
2. Play still waits behind a part of the song that is being loaded (`ThalEngine::post`, the engine's `cmdM`): 10 to 17 ms for a whole
   small song on Linux, 190 ms for a very heavy one, nothing otherwise. (Stop: `thal::stopAtOnce`. Dials: see Done.)
3. Commands as JSON text (`thal::command`, about 20 places): none of them is a note. Turn the ones used while playing (automation,
   clips) into plain calls, one at a time.
4. Fortuan OS: a processor core for sound, then blocks of 64 (1.3 ms, not 2.7).
5. A test that plays a million notes and finds every lost or stuck one.
6. Key to sound, measured with a cable from the output to the input.
7. MIDI 2.0 moves of single named notes still go by the app's thread.
