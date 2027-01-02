# Showing that Live is on

Ilja's pick of 27 December 2026 (page "Showing that Live is on": NM1 CO1 SG3 PL3 ED5 LO4 WN3 MV4 ST3 TC5, and the words that came with it).
The mode is called Live, its colour is the theme's red. Code: `arrange/live_signs.*`. The screen itself is in [live-screen.md](live-screen.md).

## What is there while Live is on

- **The sign** (`LivePlate`): a red plate "Live" in the middle of the top row, where the hints stand otherwise. Only its outline while the song
  stands. It is still while a part plays, and blinks on the beat while another part waits. Click = Live's menu.
- **The beat lamps** (Ilja's pick, 30 Dec 2026, `live.beat`): a lamp for each beat of the bar, right of the sign. The one of the beat that plays is
  lit, the others are dim. As many as the bar has beats; none while there is no room in the row. All dim while the song stands.
- **The bar** (`LiveSigns`, Ilja, 31 Dec 2026): one red bar along the top that fills from the part's start to its end, then starts empty
  again. A mark at each bar line (wider every four bars) and a white head where the song is. In a window a red frame of one width follows the
  window's round corners (macOS 26 rounds them at 16 points); full screen and maximized have the bar alone. Over the Mixer too.
- **The titles** of the Mixer and of the Notes window: a red dot, "Live" and `ArrangeScreen::liveSays()`: "Verse, 3 bars left", "Drop in 2"
  (bars, in the last bar beats), "ready". `liveTitle()` gives the piece for any other window's title.
- **Switching on**: the big word (1.1 s), the edge that draws in (0.65 s) and the sign that drops in (0.45 s) start together. With Fewer animations
  everything is there at once, without the word.
- **Grid lines** (Ilja, 30 Dec 2026): while Live is on, bars only and clear, no beats; four-bar lines strongest and 2 px (`songGridStage`, song_grid.cpp).
- **The look** (Ilja, 31 Dec 2026: easier to see, never darker or harsher): your own theme stays, track colours are shown pure and bright
  (`Theme::pure`, with `live.clips`), clips keep their notes and waves while Low latency is on, parts are larger (row 58 points high instead of 44). Nothing is faded; the building tools step back only
  if `live.stepBack` is switched on.

The Touch Bar (countdown, Live in place of esc) is in `touchbar/`.

## Settings > Live > How Live shows

| Id | Standard | |
|---|---|---|
| `live.edge` | `bar` | `bar`, `low` (bar below), `runs`, `line`, `corners`, `top`, `none` |
| `live.edgeThick` | off | a bar of 10 points in place of 6; 7 in place of 3 for the line ways |
| `live.beat` | on | the beat lamps |
| `live.black` | on | |
| `live.bigParts` | on | |
| `live.stepBack` | off | |

The same ones are in the menu of the Live button (`liveItems()`).

## The stage look (Ilja's picks, 30 December 2026)

Each group is a switch under How Live shows and in Live's menu. All are on as standard and none does anything while Live is off.

| Id | What (the pick's code) |
|---|---|
| `live.light` | dark, light (DL2), amber for late nights |
| `live.ground` | dark mode's ground: as your theme (standard), black, near black, dark grey |
| `live.countdown` | one very large number of bars at the top left, "bars, then Drop" (CD1) |
| `live.partSigns` | the waiting part is hollow with a number that counts down (WP2), its mark in the ruler blinks (NX1), the others step back (OP1) |
| `live.clips` | stronger clip colours (CL1), the playing bar lighter (PB1), silent clips a step back (OT1), "Muted" on muted clips (MU2) |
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
