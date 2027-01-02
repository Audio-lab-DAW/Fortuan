# Fortuan Bridge: Fortuan inside another DAW

A plug-in ("Fortuan Bridge" as instrument, "Fortuan Bridge FX" as effect; VST3 and CLAP, no AU yet) that joins another DAW and Fortuan on
one computer. It does what ReWire did.

## Using it
Start Fortuan once: it puts the plug-ins into your own plug-in folders (`rest/daw_install.cpp`). Then, with Fortuan running, add
Fortuan Bridge in the other DAW. Fortuan moves its output there by itself and returns to your chosen output when the plug-in goes.

- Sound: Fortuan's eight outputs as four stereo pairs; the plug-in's input arrives as Fortuan's input.
- MIDI: both ways, through the port "Fortuan Bridge".
- Transport: Play, Stop, jumps and tempo follow the other DAW. It always leads; Fortuan cannot start or stop it.
  Fortuan's loop rests while the other DAW plays. A song with tempo changes of its own keeps them.
- One plug-in is connected at a time.

## How it works
The other DAW is Fortuan's sound card (`common/daw_bridge_dev.cpp`). One frame out for every frame in, on its sample positions: nothing is
resampled and nothing drifts. Plug-in and app share memory and three signals (`common/daw_proto.h`). The delay is one block plus
Fortuan's own look-ahead; the plug-in reports it, so the DAW corrects for it. Offline bounces wait for every block.

The plug-in sends back what it got and checks a sum on what Fortuan sent: its read-only values show the delay, the frames that were not
bit for bit and the blocks that came too late.

## Checks
`aldawcheck [dir] [path to Fortuan Bridge.clap]` (native/tests/daw_bridge_check.cpp) plays a song through the bridge at blocks of 64, 512
and 2048, on the engine, the plug-in's client and the built CLAP file. The VST3 passes Steinberg's validator.
