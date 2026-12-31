# Desktops on Fortuan OS

Ilja, 27 Dec 2026: several desktops that slide with the fingers, exactly like the Mac: Fortuan, the Mixer as a full window, a
browser or anything else. Only on Fortuan OS (`fn::os::here()`); on a Mac and on Windows the system does this itself.

## What it does

- From left to right: the song, the Mixer over the whole screen, then every other program that fills the screen, in the order
  they were opened. Without a song there is no Mixer.
- Three fingers sideways slide, four while "three fingers grab" is on (`TOUCH_GRAB=on` in `data/settings.env`, read at each
  swipe). Command + left or right arrow does the same without fingers.
- The picture stays under the fingers, 70 mm for one desktop. It can be held, turned back, and caught again while it still moves.
  Let go past the middle, or with a flick, it goes on; else it goes back. One swipe is one desktop. Past the first and the last
  one it gives way a little.
- The same fingers upwards show all desktops at once, small, as Mission Control does (Ilja, 29 Dec 2026): 45 mm all the way, held and
  turned back like a slide. A click on one, or the arrows and Enter, goes there; Escape, a click beside them or fingers down go back.
  Command + up arrow does it too. Song and Mixer stand still while they are small.
- Closing the Mixer on its desktop slides back to the song. Where the Mixer stands over the song, and whether it is open there,
  is kept.
- A smaller window of another program belongs to the desktop where it was seen last and slides with it.
- Nothing slides while a dialog of Fortuan's is open, while something is dragged, or over the start picture.

## How

| Part | Where |
|---|---|
| The desktops, the fingers' path, coming to rest, what is drawn | `core/desktops.*`, no window system in it |
| Swipes and keys, other programs' windows and pictures | `platform/linux/desk_x11.*` |
| All desktops at once | `core/desktops_all.cpp` |
| The Mixer over the whole window | `MixerPanel::setDesk`, `ArrangeScreen::mixerDesk` |
| Two pictures instead of one | `Window::slide`, `Window::still` (`core/ui/view.*`) |

- **Fortuan is the compositor, only during a slide.** No compositor runs. Song and Mixer are one view tree: one is alive, the
  other a still. A slide moves finished pictures and paints no view again. Between slides nothing of this runs: the thread that
  reads the swipes sleeps in `poll`, and it is not the thread of the sound.
- **Swipes** are XInput 2.4 gestures, grabbed on the root window, so they arrive whatever program is in front. Nobody else may grab
  them. Distances are libinput's without acceleration, so the speed of the pointer changes nothing.
- **Other programs**: X's Composite extension keeps the picture of a covered program, the graphics chip takes it as a texture
  (`GLX_EXT_texture_from_pixmap`), so it goes on living while it slides. Without that extension it is one still copy. Once a
  program is in front again it draws straight to the screen, as before. While it covers Fortuan, Fortuan paints four times a second.
- **Smaller windows** that wait on another desktop carry `_NET_WM_STATE_BELOW` and stay open behind Fortuan. A program that brings
  one back takes BELOW away and activates it; it then belongs to the desktop that is seen. Sticky windows (the small video) are
  left alone.
- **Windows of plug-ins** are X windows inside Fortuan's: a slide shows a picture of each, and they are back when it ends.

## Checks

- `fortuan_native_desks_test`: pretended fingers and programs (following, turning back, flick, rest, ends, catching, no frames at rest).
- `tools/own-system/test/start_test.py --only swipe`: real swipes of a pretended trackpad in the virtual machine, with a second program.
- Not tried yet: a real MacBook's trackpad and its Radeon.
