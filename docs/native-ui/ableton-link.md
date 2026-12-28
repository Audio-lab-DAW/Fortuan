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

## Sound over the network: Ableton Link Audio
Disabled by itself, also with Ableton Link on (`link.audio`). It works with Live 12.4 and later, Push 3, Move and Note (these two only
send) and other Fortuans, on this network only, over Wi-Fi or cable. The code: `native/engine/mix/np_link_audio.h`, `link.cpp`.

- **Out:** the mix as "Main" as the meters see it, without the metronome and the listening modes, and up to four tracks or groups that
  feed the master themselves, after their fader. 16 bit. Nothing is sent while nobody listens.
- **In:** up to four stereo channels are one input device, "Ableton Link Audio" (uid `link`), a pair of inputs each. So tracks hear and
  record them like a sound card. One input device is in use at a time: a microphone and the network at once is not possible yet.
- **In time:** sound cannot arrive at the moment it is made. Fortuan's whole song waits for it (`Sync::behindMs`, shown in the window), so
  what comes in meets the song on the beat, in the speakers and in a take. The wait is as short as the network allows; it grows when
  buffers come late and gets shorter only while the song stands.
- **A take** stands where its sound was heard: it has its own reader of the network's sound, apart from what the listening tracks have in hand,
  and the wait never changes while a take runs.
- **Not yet:** while Play waits for the bar, a listening track is silent (with any input).
- **Which ones** is kept with the song (view values `linkOut`, `linkIn`), by name: a channel that comes back is heard again.

Why this one (28 Dec 2026): **NDI**'s licence does not fit open source. **AES67** and Dante want a cable, special clocks and studio gear.
**JackTrip** and **SonoBus** (GPL) are for playing over the internet and could come next; what comes in could use the same `NetFeed`.

## Ableton's rules for the name
From the Ableton Link guidelines, in the library's repository. Always "Ableton Link" in full, in text, with its state as **Enabled** or
**Disabled**. The badge is only for "works with" pages, unaltered, and never beside Ableton's own logo.

Licence: GPL-2.0-or-later, which fits ours. Systems: a Mac asks once whether Fortuan may use the local network
(`NSLocalNetworkUsageDescription`); Windows' firewall may ask once; the snap needs `network-bind`.

## Checks
- `allinkcheck DIR`: a made-up session and virtual time. Bit identity alone, waiting for the bar, 100 seconds with a sound card that runs
  0.015 and 0.03 % wrong, jumps, loops, tempo both ways, start and stop. `LINK_SHOW=1` lists the clicks.
- `allinknet SCENE.json`: a second real Link in the same program over the network. Without multicast it says so and passes.
- `allinkaudio SCENE.json DIR`: sound both ways over the network. The other plays on the half beat at 44.1 kHz; it has to land between the
  song's beats in what Fortuan plays and records (live 1.1 ms off at most, a take 0.24 ms, 28 Dec 2026). The other program needs its own copy
  of the library: it keeps a receive buffer in a static, so two in one process overwrite each other's sound.
- `fortuan_native_link_test`: the app.
