# Linking Fortuan with other programs and gear

| Way | Code | Notes |
|---|---|---|
| Ableton Link, Link Audio | rest/link_sync.cpp | ableton-link.md |
| MIDI clock, time code, Song Position | rest/midi_sync.cpp, engine/mix/np_sync.h | send and follow |
| MIDI Machine Control | same | Locate, Deferred Play and Stop out; Stop, Play, Pause and Locate followed. Record is not followed |
| Stay locked | DriftLock in np_sync.h | while following, what drifts past 30 ms is corrected; a fixed delay is kept. Off while recording or looping |
| Port "Fortuan" (Mac) | platform/mac/midi_mac.cpp | other programs pick it, no IAC bus needed. Not on Windows yet |
| Mixing surfaces, OSC | ctl/mackie.cpp, ctl/osc_remote.cpp | osc.md |

Not tried with another real program yet: Machine Control, Stay locked and the port have tests only.

Not built: a plug-in that puts Fortuan inside another DAW, audio time code (LTC), a virtual audio device, AAF.
