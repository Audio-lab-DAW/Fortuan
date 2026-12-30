# Showing that Live is on

Ilja's pick of 27 December 2026 (page "Showing that Live is on": NM1 CO1 SG3 PL3 ED5 LO4 WN3 MV4 ST3 TC5, and the words that came with it).
The mode is called Live, its colour is the theme's red. Code: `arrange/live_signs.*`. The screen itself is in [live-screen.md](live-screen.md).

## What is there while Live is on

- **The sign** (`LivePlate`): a red plate "Live" in the middle of the top row, where the hints stand otherwise. Only its outline while the song
  stands. It is still while a part plays, and blinks on the beat while another part waits. Click = Live's menu.
- **The beat lamps** (Ilja's pick, 30 Dec 2026, `live.beat`): a lamp for each beat of the bar, right of the sign. The one of the beat that plays is
  lit, the others are dim. As many as the bar has beats; none while there is no room in the row. All dim while the song stands.
- **The window's edge** (`LiveSigns`): a red line along the inside of the window, over the Mixer too. As standard it runs with the part: once round
  the window, clockwise from the top left corner, from the part's start to its end, over a faint line all the way round.
- **The titles** of the Mixer and of the Notes window: a red dot, "Live" and `ArrangeScreen::liveSays()`: "Verse, 3 bars left", "Drop in 2"
  (bars, in the last bar beats), "ready". `liveTitle()` gives the piece for any other window's title.
- **Switching on**: the big word (1.1 s), the edge that draws in (0.65 s) and the sign that drops in (0.45 s) start together. With Fewer animations
  everything is there at once, without the word.
- **Grid lines** (Ilja, 30 Dec 2026): clear while Live is on. Beats clear, bars stronger, four-bar lines strongest and 2 px (`songGridStage`, song_grid.cpp).
- **The look**: black (the theme Stage, `AppFrame::partsLive`; a theme picked by hand while Live is on shows until Live goes off), larger parts
  (row 58 points high instead of 44) and the building tools a step back: the buttons over the tracks and those of the top row at 55 %, the whole
  row back at full strength under the pointer. Devices, macros, the Mixer and the transport bar stay as they are, and everything keeps working.

The Touch Bar (countdown, Live in place of esc) is in `touchbar/`.

## Settings > Arrange > How Live shows

| Id | Standard | |
|---|---|---|
| `live.edge` | `runs` | `runs`, `line`, `corners`, `top`, `none` |
| `live.edgeThick` | off | 7 points in place of 3, for every edge |
| `live.beat` | on | the beat lamps |
| `live.black` | on | |
| `live.bigParts` | on | |
| `live.stepBack` | on | |

The same ones are in the menu of the Live button (`liveItems()`).

## The stage look (Ilja's picks, 30 December 2026)

Each group is a switch under How Live shows and in Live's menu. All are on as standard and none does anything while Live is off.

| Id | What (the pick's code) |
|---|---|
| `live.light` | dark, light (DL2), amber for late nights |
| `live.ground` | dark mode's ground: black, near black, dark grey as standard (BG2) |
| `live.countdown` | one very large number of bars at the top left, "bars, then Drop" (CD1) |
| `live.partSigns` | the waiting part is hollow with a number that counts down (WP2), its mark in the ruler blinks (NX1), the others step back (OP1) |
| `live.clips` | stronger clip colours (CL1), bar lines only (GR2), the playing bar lighter (PB1), silent clips far back (OT2), "Muted" on muted clips (MU2) |
| `live.tracks` | name, large M and S, wide level (HD1, ME2), too loud (CP1), recording red (RC2), thick selection (SE1), more space (LN2), gold frame and lock on a held track (HE5), master bars with a dB scale and LUFS (MX5) |
| `live.lines` | thick automation with dots and the value now (AL2) |
| `live.dials` | the Stage window's dials thicker, numbers larger (MC1) |
| `live.warn` | a warning or error shows large in the middle until pressed (WA2) |

While recording, `live.tracks` also draws the take as a red striped clip over its track (RC1).

## What it costs

At rest nothing. The edge is an overlay of four strips of 10 points, one a side, so nothing under it is painted again and no layer of the window's size
is ever needed; it moves with the meters, 30 times a second at most. The sign is painted again only while a part waits, and two lamps once a beat. Switching on
changes the theme once.

Test: `fortuan_native_live_screen_test --out DIR` (pictures `signs-*.png`).
