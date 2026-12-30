# Dials that turn smoothly and stand sharp (Ilja, 30 Dec 2026)

A screen is a grid of pixels, so a slanted edge is never as sharp as an upright one. What the app does about it
(`native/app/core/ui/sharp_hand.cpp`):

1. **Free while it turns, sharp at rest.** A moving hand is a line at its exact angle. 0.05 s after it is let go (0.15 s after the
   wheel, 0.4 s when held or automated) it eases to its place in 0.12 s. The value never changes. A resting hand ignores a change
   too small to see (under 1.5 degrees within its place), so slow automation does not twitch.
2. **60 uneven places.** Every half degree was measured at five sizes; the 60 best keep every gap under 5.6 degrees.
   48 places scored worse, 66 and 72 no better.
3. **A pattern per place.** 75 small variations (shift up to a quarter pixel, width, length) are tried once; the one with the
   fewest soft pixels, the straightest edges and the same weight is kept in memory. One search serves eight mirrored places.
4. **Correct light.** Half-covered pixels are mixed as light, not as screen numbers, so slanted hands are not thinner.
5. **Whole pixels.** The hand's width is a whole number of pixels, and the hub moves (under a pixel) to where that width fits.

## Measured (hand of a 30 point dial, ink on its cap)
Softness: 0 = only full and empty pixels. Uneven: how far the edges stand off a straight line, in pixels.

| size | before: average, softest | now: average, softest | edges off their line |
|---|---|---|---|
| 100 % | 0.92, 1.18 | 0.22, 0.30 | 0.19 |
| 150 % | 0.61, 0.74 | 0.19, 0.25 | 0.15 |
| 185 % | 0.48, 0.56 | 0.20, 0.32 | 0.12 |
| 200 % | 0.43, 0.51 | 0.18, 0.24 | 0.12 |

At 185 % even the softest place is now sharper than the sharpest one was (0.36). Exactly equal is not possible: upright and flat
hands stay the sharpest (0.08). Harder edges (Scaling Lab > Dials > Harder) are sharper still, but their steps show more.

Time to draw a resting hand on the processor: 1.3 microseconds, the line was 3.9. A search takes 0.4 to 1.4 ms, once per place and size.
Graphics chips were not timed.

Test: `fortuan_native_pixel_test` (hands). To add a place or a size: measure first, `handLook()` gives the numbers.
