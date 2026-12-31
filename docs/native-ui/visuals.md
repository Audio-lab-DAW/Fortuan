# Visuals on a second screen

View > Visuals on Second Screen (also in the command search). Mac only so far. It opens a full-screen window on the screen
Fortuan is not on; with one screen, or with mirroring on, it says so. Unplugging the screen closes it.

- What plays it: every note that is played live (Push, MIDI keyboard, computer keys). Kick: light from below and the picture
  pushes closer. Snare: a flash from above, never more than 3 a second. Hats: sparks. Other notes: a light each, left to right
  by pitch. "Dim flashing lights" of the computer dims it.
- No stills (Ilja, 31 Dec 2026): the screen shows moving pre-rendered video from video models, in time with the music and
  matched to sounds (a clap on screen for a clap), with light and the played pads as options. Video is not built yet; until
  then it is light on black. The Show can draw a frame behind the light (`Show::pictures`).
- A screen is connected while Fortuan runs: a small notice "Start Visuals?" (Start, Not now, Don't ask again for that screen).
- While they run, a small preview sits in the lower right of the arrangement (command "Visuals Preview" turns it off).
- Rest: it draws while the song plays and for 8 seconds after the last note, then the picture stands and nothing is drawn.
- Code: `native/app/visuals/` (show.cpp draws and knows nothing of the app, wall.cpp joins it to the app),
  `FNWallView` in `platform/mac/main_mac.mm`. Test: `tests/visuals_test.cpp`.
- Choices: SDK part `visuals` (Live & Push). Built from the picks: ask on connection, small preview, one shared animation is
  picked but not applied yet, no text on screen.
- Not built: video clips; the Windows and Linux windows; the choices other than the starting answers; the notes of the song's own clips (only played notes move it).
