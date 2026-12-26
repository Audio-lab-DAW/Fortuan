# The Touch Bar

Ilja's pick TB2 (26 Dec 2026): "the Touch Bar shows the song, drag to move the playhead", for the 2017 15-inch MacBook Pro
that runs Fortuan's own system (tools/own-system). The code is `native/app/touchbar/`.

| File | What |
|---|---|
| `strip.h` | the way to the glass: show a picture, take touches, send a key, change a light. Knows nothing of what is shown |
| `t1bridge.cpp` | that way on Linux: T1Bridge's socket `/run/t1bridge/touchbar.sock` (github.com/standardagents/t1bridge, docs/interfaces.md, hardware IPC version 1) |
| `strip_none.cpp` | macOS, Windows, the web: no strip |
| `bar.cpp` | what always stands there: Esc, the button for volume and brightness, F1 to F12 while Fn is held |
| `page.h`, `song_page.cpp` | the pages. So far one: the song |

A new page is a class with `changed`, `paint`, `down`, `move`, `up`. It draws in points (the bar is 30 high) and never learns
where the picture goes, so the same pages can serve Apple's own Touch Bar support on macOS: that needs one more `Strip`.

## The song page

- The parts' names, the clips of every track in its colour, the loop, the playhead. What has been played is darker.
  Tracks without clips take no room.
- A finger that rests shows bar, part and time beside it and moves nothing. After 8 points it is a drag.
- Stopped: the playhead goes with the finger. Playing: the music goes on, and it jumps when the finger is lifted.
- While recording and in Live the page only shows.
- The drag holds to bar lines, and to beats where a beat is at least 16 points wide.

## When it is there

With `FORTUAN_SYSTEM=1` (the system's session sets it), or for trying with `FORTUAN_TOUCHBAR=<socket>`. T1Bridge lets one
program draw at a time, and its own keys (`t1-touchbar.service`) are there first: Fortuan asks for the bar, and stops that
service if it gets no answer within 1.5 s. The session starts the service again when Fortuan has ended, so there is always an
Esc key. If the service goes away, Fortuan tries again after 0.5 s, later every 30 s.

When the screen goes dark, `fortuan-awake` writes `$XDG_RUNTIME_DIR/fortuan.dark`, and the bar goes black too. The first touch
then only brings the picture back.

## Cost

No loop and no timer of its own. The bar is compared with the app's own frames, at most 60 times a second, and only the part
that changed is drawn and sent. The song without its playhead is one kept picture. The playhead moves in whole pixels, so
in a long song most frames send nothing.

## Checks

`fortuan_native_touchbar_test --out DIR` runs the page and the buttons, then a pretended T1Bridge that speaks its protocol, and
writes pictures. It has never run on a real MacBook.
