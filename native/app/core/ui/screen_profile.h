// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the screen under the window is made of (Ilja, 30 Dec 2026: "detect the type of screen and array").
// frame/screen_find.cpp fills it in when the window comes onto a screen; drawing code asks it, nothing else sets it.
#pragma once
#include <string>

namespace fn::ui {

// where red, green and blue stand inside one pixel
enum class ScreenDots {
  Unknown,
  Stripe,    // side by side: LCD screens, new OLEDs with stripes
  Triangle,  // green above, red and blue below it: Samsung's QD-OLED
  White,     // stripes with a white dot: LG's OLED
  Diamond    // shared dots: phones and OLED laptops
};

struct ScreenProfile {
  ScreenDots dots = ScreenDots::Unknown;
  std::string name;        // "Odyssey G80SD"
  float pxPerMm = 0;       // 0 = not known
  bool resampled = false;  // the system enlarges or shrinks the finished picture: no drawing can be exact
  bool verified = false;   // known for sure and shown pixel by pixel
  bool perColour() const { return dots == ScreenDots::Triangle && !resampled; }
  bool operator==(const ScreenProfile&) const = default;
};
inline ScreenProfile screenProfile;

// how far a colour's dot stands from the middle of its pixel, in pixels: 0 red, 1 green, 2 blue; y goes down
struct DotAt { float x, y; };
inline constexpr DotAt kTriangle[3] = {{-0.25f, 0.25f}, {0, -0.25f}, {0.25f, 0.25f}};

}  // namespace fn::ui
