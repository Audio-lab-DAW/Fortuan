# Fortuan Native: OSC (phones, tablets, lights and visuals)

Code: `native/app/ctl/osc.*` (messages and the network port), `ctl/osc_remote.*` (what they do), `rest/osc_window.cpp` (View > OSC
Remote Control…, also from Controllers and Settings). Test: `tests/osc_app_test.cpp`, part of `fortuan_native_ctl_test`.

## Who is heard
- Off until the user switches it on (`osc.on`); then it is on again after a restart.
- A device nobody allowed changes nothing. Its messages are thrown away in the port's thread; the app gets its address only and asks once:
  This time (until Fortuan closes), Always (`osc.allowed`), Block. Only addresses of a private network can ask, never the internet.
- There is no message that opens, saves, deletes or closes anything, and none that runs a command by its name. Keep it so.
- **What this does not protect against:** OSC over UDP has no password and no encryption, and an address can be faked by someone who is
  already on the same network. The window says so. Something that needs more must not go over OSC.

## Addresses
UDP, port 9000 in (`osc.port`), answers to port 9001 of each allowed device (`osc.answers`). Tracks count from 1. A button sends 1; 0 (let
go) does nothing. Values are 0 to 1 and held in their range.

| Address | What it does | Sent back |
|---|---|---|
| `/play` `/stop` `/toggle` `/record` `/home` `/undo` `/redo` | Transport, undo | `/play` `/record` |
| `/loop` `/metronome` | 0 or 1 | yes |
| `/tempo` | Beats per minute | yes |
| `/bar` `/beat` | Go to a bar (from 1) or a beat of the song (from 0) | yes |
| `/next` `/prev` | Next or previous section or marker | |
| `/part/1` | That part in Live, else that section | `/section` (name) `/section/number` |
| `/track/1/volume` `pan` `send/1` | Place of the fader or knob | yes |
| `/track/1/mute` `solo` `arm` `select` | 0 or 1 | yes |
| `/master/volume` | Place of the fader | yes |
| `/knob/1` to `/knob/8` | The selected device's 8 knobs | yes, with `/knob/1/name` and `/text`, `/device` |
| `/device/next` `prev`, `/knobs/next` `prev` | Another device, the next 8 knobs | |
| `/refresh` | Everything once more | |
| | Only sent | `/count` (of the bar) `/time` (seconds) `/tracks` `/track/1/name` `color` `level` `/master/level` |

- `.../z` 1 and 0 (TouchOSC's touch messages) hold and let go a fader: one undo step, and automation does not pull against the hand.
- `/track/1/volume` is the place of the fader since 1.869 (before: the bare gain).
- The 8 knobs are those of `ctl/follow.h`, the same as on a Mackie, a template or the planned phone page.

## What goes out
- To every allowed device, and to the places typed under Lights and visuals (`osc.sendTo`), which are never listened to.
- Only what changed, in bundles of at most 1200 bytes. While the song plays: beat, count, time, section and levels up to 20 times a second
  and once more exactly on each count; faders that automation moves 5 times a second. Stopped and nothing moves: nothing is sent, no wakes.
- A value a device sent itself is not sent back to it for 0.4 s, so its fader does not shake under the finger.
- UDP does not tell when a message is lost: what changed is sent a second time after a second (not bar, count, beat, time and levels).
- The first 128 tracks.

## Not done
- Not tried with a real phone, TouchOSC, a light desk or a visuals program. No automatic discovery (Bonjour) and no ready TouchOSC layout.
- macOS asks once whether Fortuan may reach the local network; the text it shows is `NSLocalNetworkUsageDescription`.
