// Fortuan Native: how sharp things are drawn, as Ilja picks it in the Scaling Lab (frame/scale_lab.h). The drawing code asks
// this; nothing else sets it. The values here are what the app uses until a pick says something else.
#pragma once
namespace fn::ui {

struct Sharp {
  bool icons = true;   // menu and tab pictures fitted to whole pixels; false = only enlarged
  int iconLine = -1;   // their lines: -1 a pixel thinner (Ilja, 30 Dec 2026), 0 as drawn, 1 a pixel thicker
  int line = 0;        // thin lines of the song: 0 = one pixel at every size, 2 = always two pixels
  bool wave = true;    // waves end on whole pixels; false = a soft last pixel
  float hand = 2;      // edges of a resting dial's hand: 1 = as soft as they fall, 3 = nearly hard (core/ui/sharp_hand.h)
  bool scroll = true;  // the song scrolls by whole pixels
  bool operator==(const Sharp&) const = default;
};
inline Sharp sharp;

// a thin line of the song, device pixels
inline float hairline() { return sharp.line == 2 ? 2.f : 1.f; }

}  // namespace fn::ui
