# Speaker setups: any number of speakers on any cards

Ilja, 27 Dec 2026: "eventually I want surround sound support in general. Or have a completely custom setup with, for instance, let's say 4
or 5 speakers, or maybe 3 only. So we can have single instruments coming through a single speaker", "one interface with 2 outputs, that's
your 2 first speakers, then a totally different interface with 2 more speakers", "with my AMS24 I already have 4 channels", "then being
able to tune that by placing microphones", "let's just slowly start implementing that". Small speakers like the Bose SoundLink Mini II
count, too.

This page is the sound engine's side. What you see (placing speakers in a room) is drawn elsewhere; research on rooms, small speakers
and the AMS-24: `/mnt/project-files/room-correction/speaker-setups.md`. Several cards in step: `several-sound-cards.md`.

## The stages

1. **Every output is a speaker** (built, this page). Each output of each card can be a speaker with its own share of the song's left and
   right, its level and its delay. Find one by its noise. A microphone hears when and how loud each arrives, and the engine says what
   makes them arrive together and equally loud. No window yet.
2. **A track or group to one speaker or a set** (built, below). Four buses beside the master: a track sent to one leaves the master's
   sum and arrives at its speakers at the same sample as the rest. When its speakers are gone it is heard in left and right again.
3. **A place between speakers.** A sound's place in the Mixer's Stage view becomes shares of the speakers around it (by distance and
   direction from the measured places), so it can move through the room. Speakers of different kinds are matched in level first.
4. **A curve per speaker** (built, below). Measure each speaker from a microphone. Apply its own room correction after its share of
   left, right and the speaker buses. A small speaker can hand part of its bass to a larger one.
5. **Surround as named layouts** (quad, 5.1, 7.1) on top of 1 to 4, a sub's share, and export of one file per speaker.

## Stage 1, what there is

- `{"cmd":"speakers","list":"[{id, uid, ch, l, r, db, ms}, ...]"}`: up to 16. `uid` = its card ("" = the output of Settings > Audio, the
  leader), `ch` = which output of that card (0 = the first), `l` and `r` = its share of left and right (-1 to 1, below 0 = turned over),
  `db` = -60 to 0, `ms` = 0 to 500 later. A card other than the leader has to be switched on with `cards`. An output without a speaker is
  silent. With an empty list nothing of this runs: each card plays left and right on its pair, not one sample differs.
- `{"cmd":"speakerstat"}`: each speaker `plays`, is `finding` (its card is not in step yet) or is `off` with the reason: its card is not
  switched on, not connected, has no such output. It keeps its place in the list and plays again by itself.
- `{"cmd":"speakerfind","id":…}`: soft bursts of noise from that one for three seconds, the others silent.
- `{"cmd":"speakerline"}`: a sweep of one second from each speaker in turn into one microphone, about 2 s a speaker.
  `{"ev":"speakerline","speakers":[{id, at, level, ms, db}]}`: `at` = ms it arrives after the earliest, `level` = dB below the loudest
  (both as the speaker is: its own `ms` and `db` are taken out), `ms` and `db` = what to give it so that all arrive together and as loud
  as the quietest. A speaker the microphone did not hear is named in `silent`.
- A delay or level that changes glides (20 ms from one delay into the other), nothing clicks.
- All four device layers hand over every output (`ChannelFn` in `common/coreaudio.h`): Core Audio, WASAPI, ALSA and the pretend device.

## Stage 2, what there is

- `{"cmd":"speakerroutes","list":"[{track, bus}, ...]"}`: up to 32 tracks or groups, each to one of four buses (0 to 3); several may share
  a bus. The answer says for each: `routed`, `in a group` (only what feeds the master itself can go, so route its group, or take it out
  of the group) or `not in the song`. The list stays through every change of the song; an empty list ends it.
- A speaker's share of a bus: `"buses":[{b, l, r}]` in `speakers`, beside its share of left and right. One instrument on one speaker:
  the track to bus 0, that speaker `l` 0, `r` 0, `buses` `[{b: 0, l: 0.5, r: 0.5}]`. A stereo group on two speakers: one takes the bus's
  `l`, the other its `r`.
- A bus is the track's sound after its fader and pan, as late as the master would have had it (delay compensation counts it), with the
  master's volume and the output's level. It goes **past** the master's devices, the master's meters, the listening stage and room
  correction.
- **Its speakers gone** (unplugged, the card off, no speakers set): the bus goes back into left and right, so the track is still
  heard. The moment one of its speakers plays again it leaves them again.
- Never in an export: there everything is in the master, as always.
- With no routes not one sample differs (the live song against the offline render, sample for sample, still passes).

## Stage 4, speaker curves

Calibration plays a quiet sweep through one physical speaker at a time. It checks the signal against two timed reference chirps,
checks the sweep's arrival and level above the noise, and keeps the previous curves if a speaker is missing or the signal is unclear.
Each speaker gets up to six cuts. A cut is at most 3 dB and the sum of cut depths is at most 6 dB. Curves fade over 250 ms and
add no delay. Cut frequencies are stored in Hz and prepared at the card's rate. The card UID and channel belong to the speaker's
profile, so reordering or reconnecting the setup cannot move its curve to another output.

- `{"cmd":"speakerroom","action":"measure","id":"small","ch":0,"db":-24,"sec":2}` measures one speaker. Omit `id` to measure
  up to eight playing speakers. Each needs its own output. A microphone UID is optional. The song stops for the sweep and the
  output level applies to the probe. The `speakerroom` event says whether the full batch was applied and gives a reason and the
  speaker ID when a sweep failed.
- `{"cmd":"speakerroom","action":"status"}` shows the curves, bass route, Freeze and Undo state, and a change list with Unix time in
  milliseconds, reason and speaker IDs. Corrections and the list live for the engine session.
- `{"cmd":"speakerroom","action":"freeze","on":true}` holds the curves and stops a running measurement. Use `false` to allow a
  new measurement, `stop` to cancel only the measurement, `clear` to clear the correction, and `undo` for the last correction change.
- `{"cmd":"speakerroom","action":"bass","from":"small","to":"large","hz":100}` transfers half of the filtered bass to a larger
  speaker on the same card. Set `hz` from 40 to 150, or 0 to clear. The transfer comes before the two speakers' curves and fades
  over 250 ms. It needs both outputs, so the small speaker keeps its bass if the destination is unavailable.
- The curves are used only for monitoring. Recording bypasses them and the bass transfer. Exports follow the song's normal
  offline signal path. During ordinary playback the curves hold. Calibration watches mic coherence while the known probe plays.
  Existing stereo room correction remains a separate listening control.

Checks: `native/tests/speaker_eq_check.cpp` and `tools/native-lab/np_speaker_room_check.py`.

## Distances

- 1 ms = 34.3 cm. From one microphone spot `at` says how much **further** one speaker is than another, exact to about a centimetre for
  speakers of one card.
- Between cards `at` also holds what the cards' own converters differ by, which is what `ms` has to make up, but it is no distance.
- **The microphone at a speaker** solves both. At speaker A, measure; at speaker B, measure. The way from A to B is half of
  (B's `at` heard at A, minus A's own) plus (A's `at` heard at B, minus B's own), times 34.3 cm; half the difference of the two is what
  their cards differ by. Three distances give the angles (the research page, section 3). No loop-back cable is needed.
- Bluetooth has no distance worth the name: its delay is long, only roughly reported and jumps when the link stutters. It can be made
  to arrive together; `cardstat` counts its gaps, after one it should be measured again.

## What is not there yet

- No window and nothing in the app's files: the engine's commands only.
- A track inside a group cannot go alone. A routed track is missing in the master's meter and gets no limiter of its own: it is only
  held at full scale.
- Not tried on a real card with more than two outputs (AMS-24: 1/2 = rear and headphones A, 3/4 = headphones B), on two real cards, on
  Windows or on a Mac: pretend cards with four outputs each, and a pretend room for the microphone.

Code: `native/engine/mix/np_cards.h` (Stage: one card's outputs), `native/dsp/al_lineup.h` (when and how loud), `native/common/*`
(every output of a device), `native/engine/thalamus/parts/record.inc` (the commands). Checks: `tools/native-lab/np_speakers_check.py`
(29), `tools/native-lab/np_speaker_tracks_check.py` (18), `native/tests/follow_check.cpp`. Stage 2: `native/engine/mix/np_buses.h` (the
buses and which track goes where), `BusNode::spk` and `BusGraph::spkQ` in `bus_graph.h` (the master's sum lets them out).
