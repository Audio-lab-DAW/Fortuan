# Live: the clip dials

Ilja's picks of 31 December 2026 in the Desktop SDK (`clipdials.PL` = 3, `clipdials.WH` = 3): the dials of the playing clip stand in a fixed column
beside Hold, and every clip has its own four. Code: `arrange/clip_dials.*`.

- **Where**: between Hold and the tracks, only while Live is on, about 200 points wide. Four dials a track, always in the same places.
  Rows lower than 52 points show none. Setting `live.clipDials` (on as it comes), also in the Live button's menu.
- **Which clip**: the one under the track's playhead (a held track has its own), the upper one where two lie over each other. In a gap the next
  clip of the part, so its dials are there before it plays. While a dial is held its row stays as it is and follows on release.
- **Which knobs**: `"dials"` on the clip, an array of four knob ids (`song/knobs.h`, "" = empty place), written through `Song::editClip` for every
  repeat of the clip. A clip without it shows the standard four: two of the instrument, the first of the effects, a send or the pan, and the level.
  They depend only on what stands on the track. A clip copied to another track shows that track's knob of the same name; a removed device leaves the place empty.
- **Turning** is `ArrangeScreen::turnKnob`, as on the device: the hand wins over automation, a part's mix keeps it. There is no rule of its own for clips.
- **Right-click** a dial (or press an empty place): the likely knobs, all knobs by device, Leave Empty, Use These on Every Clip of Track, Standard Dials.
  `knobSpots` names the knobs, so MIDI learn and macros find them here.
- **Envelopes**: a clip's envelopes stand beside its dials as small pictures. Drag one to another row = it moves to the clip that plays there, Alt = a copy.
  Click = its lane opens or closes. Right-click = Bypass, Show Lane, Remove. The place for them is there once a clip of the song has an envelope.

Cost: the dials stand on one plane that is moved for a scroll. The playhead only compares two numbers a row; dials are made again when a clip with
other knobs plays. Moving values go with the header numbers, 30 a second.

Test: in `fortuan_native_live_screen_test`.
