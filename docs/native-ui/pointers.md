# The pointer and the tools' pictures

Ilja, 27 Dec 2026: different pointers to choose from in Fortuan OS, one of them very visible, and settings for how the tools' cursors
look and behave on every system. The looks and the choices: the picker page "Pointers and tool cursors". Every picture is drawn for
Fortuan; the Mac's and Windows' own ones are protected, "Round" and "Classic" are only in their manner.

## Pictures (`core/pointers.*`, `core/pointer_shapes.inc`)
- Paths on a grid of 32, 0.8 points a step, each with its exact point. A picture is an edge, the body and thin lines in it; edge 3 has
  a second edge in the opposite colour, so it is seen on any ground.
- `pointerLook()` is the choice; `cursorPicture` draws with it, `pointerPicture` with any other. A new `Cursor` needs a picture in
  `toolOf` or a role there, a name in main_web.cpp and a line in main_mac.mm.
- The picture IS the hardware pointer, its light or ring too: nothing is drawn by the app while it moves. 256 pixels is the most.
- `Host::pointersChanged` throws the made ones away.

## Tools, everywhere (Settings > Look > Pointer, ids `pointer.`)
- Guide line and words: `ArrTimeline::toolAim`, `PrCanvas::toolAim` (arrange/tool_aim.cpp) say them, the overlay draws them. The line
  stands where the click will land, snapped as the tool snaps; tools that take what is under them get it at the pointer.
  Both lines are one pixel of the screen thin and very faint (Ilja, 28 Dec 2026).
- Arrow after one use: at the release, for the chosen tool only (a tool on a key or another button ends by itself). Not for Warp and
  Pitch, which are ways of working. Shift keeps it.
- Hide while a dial turns: a view says `holdsPointer()` and shows up-down; after 2 points of movement the window asks
  `Host::holdPointer`. The view gets places beyond the window's edge, and at the release the pointer is where it was. Mac: the pointer
  is let go of the mouse; Windows: it is put back after every step (not for a finger, a pen or a remote desktop); Linux: SDL's
  relative mode; web: not there.
- Ring at every click: `Window::paintMarks`, over the finished picture, with frames only while there is one.

## Fortuan OS (Settings > System > Pointer look, ids `sys.`)
- `sys.look` 0 = the system's (Adwaita), else a place in `kLooks`. Colour and edge 0 = the look's own.
- Other programs: `os/pointer_theme.*` writes `~/.icons/Fortuan` in X's form, and `fortuan-system/pointer` names it to X. Programs that
  start from then on have it; open ones keep theirs.
- Find: shaking (own-system-settings.md), with a spotlight, or Control twice within 0.4 s. Hide: at the first letter in a text field,
  and in Live after 3 seconds without a move; `platform/linux/pointer_life.h`.

## What it starts with (Ilja's pick, 28 Dec 2026)
Cross as the look, white, thin edge; hides while you type; guide line for time and height; each tool itself in its own colour, with
place and action beside it. Codes: PT7 CL2 ED1 SZ1 SE0 FN2 HD2 TC1 TS1 TK3 GL2 RO2 DR2 AF1 CK0.
