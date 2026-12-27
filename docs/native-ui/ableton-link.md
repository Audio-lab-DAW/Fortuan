# Ableton Link

The song keeps the tempo and beat of the other music apps and devices on the same network, and starts and stops with them. Disabled until
somebody sets Settings > Record and MIDI > Ableton Link to Enabled (or Transport > Ableton Link…). Before that Fortuan has no socket and no
thread for it.

| Part | File |
| --- | --- |
| Ableton's library, 4.1.1, fetched at build time (`ABLETON_LINK_ROOT` uses a copy) | `al_add_link` in `native/CMakeLists.txt` |
| The network: one `ableton::LinkAudio`, made when it is enabled for the first time | `native/engine/thalamus/link.cpp` |
| Holding the song to the session, on the device's thread | `native/engine/mix/np_link.h`, `native/engine/thalamus/parts/link.inc` |
| Tempo, Play and Stop of the others in the app; the window | `native/app/rest/link_sync.cpp` |
| The sign in the transport bar (`transport.link`), there while it is Enabled | `LinkSign` in `native/app/arrange/frame_bars.*` |

## How it behaves
- **Nobody else there:** the network follows the song. The sound is the same, bit for bit.
- **Others there:** Play waits until the session is at the same place of the bar. A jump while playing lands as far into the bar as the
  session is. While the song plays it is held to the session's beat: the clocks of a sound card and a network differ by a few thousandths of
  a percent, so now and then a block is made one sample longer or shorter and drawn smooth. More than 40 ms off, it jumps once.
- **Tempo:** whoever changes it last sets it for all. One turn by somebody else is one undo step here. A song with its own tempo changes
  keeps them and leads.
- **Start and stop together** (on as it comes) reaches those who have it on in their app too. Joining while the others play starts nothing.
- **Live with parts and a set list** keep their own places: they take the tempo and wait for the bar, but never jump.

## Ableton's rules for the name
From the Ableton Link guidelines, in the library's repository. Always "Ableton Link" in full, in text, with its state as **Enabled** or
**Disabled**. The badge is only for "works with" pages, unaltered, and never beside Ableton's own logo.

Licence: GPL-2.0-or-later, which fits ours. Systems: a Mac asks once whether Fortuan may use the local network
(`NSLocalNetworkUsageDescription`); Windows' firewall may ask once; the snap needs `network-bind`.

## Checks
- `allinkcheck DIR`: a made-up session and virtual time. Bit identity alone, waiting for the bar, 100 seconds with a sound card that runs
  0.015 and 0.03 % wrong, jumps, loops, tempo both ways, start and stop. `LINK_SHOW=1` lists the clicks.
- `allinknet SCENE.json`: a second real Link in the same program over the network. Without multicast it says so and passes.
- `fortuan_native_link_test`: the app.
