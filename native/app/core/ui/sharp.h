// Fortuan Native: how sharp things are drawn, as Ilja picks it in the Scaling Lab (frame/scale_lab.h). The drawing code asks
// this; nothing else sets it. The values here are what the app uses until a pick says something else.
#pragma once
#include <algorithm>
#include <cmath>

#include "core/ui/screen_profile.h"

namespace fn::ui {

struct Sharp {
  bool icons = true;   // menu and tab pictures fitted to whole pixels; false = only enlarged
  int iconLine = 0;    // their lines: -1 a pixel thinner, 1 a pixel thicker
  int line = 0;        // thin lines of the song: 0 = one pixel at every size, 2 = always two pixels
  bool wave = true;    // waves end on whole pixels; false = a soft last pixel
  int dial = 0;        // places of a dial: 0 = as many as its ring has pixels, else that many
  bool scroll = true;  // the song scrolls by whole pixels
  bool operator==(const Sharp&) const = default;
};
inline Sharp sharp;

// A thin line has one real thickness on every screen (Ilja, 30 Dec 2026): "one pixel" was picked on a screen of 5.47 pixels a
// millimetre. Elsewhere it is the nearest whole number of pixels, and what rounding adds or takes is made good in its strength.
inline constexpr float kPickedOn = 3840 / 702.f;
inline float hairlineWant() {
  const float n = sharp.line == 2 ? 2.f : 1.f, q = screenProfile.pxPerMm;
  return q > 1 && q < 60 ? n * q / kPickedOn : n;
}
inline float hairline() { return std::max(1.f, std::floor(hairlineWant() + 0.5f)); }             // device pixels
inline float hairlineLight() { return hairlineWant() / hairline(); }                               // times the line's own strength: 0.55 to 1.5
// where a dial's value v (0..1) shows; ring = the length of its ring in device pixels
inline float dialPlace(float v, float ring) {
  const float n = sharp.dial > 0 ? float(sharp.dial) : 2 * std::max(4.f, std::round(ring / 2));
  return std::round(v * n) / n;
}

}  // namespace fn::ui
