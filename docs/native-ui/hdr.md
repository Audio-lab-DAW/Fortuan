# HDR light

Ilja, 31 December 2026: Fortuan supports HDR and OLED screens, on the screens of today and of later, plugged into the drawing.

## The goal, as numbers
| Goal | Where it stands (31 Dec 2026) |
|---|---|
| Nothing that is not lit changes: the float picture differs from the 8-bit one by at most 1 of 255 | Met in `hdr_test` |
| Lit things reach up to 4 times white | Met in `hdr_test`; not yet seen on a real screen |
| HDR costs under 1 ms of the graphics chip per frame at 4K | Not measured. The guard below switches HDR off if frames get tight |

## How it works
- `core/ui/hdr.h`: `shine(colour, what, amount)` is the only way to draw brighter than white. `hdr` says whether the window
  draws HDR now; `hdrPlan` decides (screen, "HDR light", Energy saver, Lightest look, the guard).
- A screen is never known by name. The system says how far above white it goes (`Host::screenLight`), so later screens work.
- `hdr.on`: the window and its kept pictures are 16-bit float in extended sRGB, so blending and text are as before.
- `core/hdr_app.cpp` asks again when the screen, a setting or the Energy saver changes.

| System | What "connecting to the screen" is there |
|---|---|
| Mac | The Metal layer asks for extended range (EDR). macOS keeps white where it is and gives the headroom the screen has now |
| Windows | With HDR on in Windows, the swap chain holds scRGB (16-bit float). White follows the system's "SDR content brightness" |
| Linux | Nothing yet: the window draws with OpenGL, which gets no HDR there. It needs a Vulkan window on Wayland |
| Android, iPhone | Fortuan has no app there |

No system lets a program drive the panel's dots: the system's compositor and the screen's own electronics stay between.

## OLED
- Only small things that move or flash shine: the playhead while it runs, meter peak lines at -1 dB and over, the Mixer's
  over-0 dB triangle. A standing playhead and every still part of the interface never pass white.
- New lit things go through `shine()` with an amount that is 0 when the thing stands still.

## Cost
A float picture moves twice the bytes of an 8-bit one. At 4K one full copy to the screen reads and writes about 133 MB
instead of 66 MB. `HdrGuard` averages the graphics chip's time over 240 frames; over 75 % of the time between two frames,
HDR goes off until the next start.
