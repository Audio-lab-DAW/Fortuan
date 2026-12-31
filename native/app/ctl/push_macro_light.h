// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how the effects on the dials look on the Push (perform/macros.h). Ilja's picks of 30 Dec 2026: an effect's thin button
// does what the effect does, one that is off stands dim and still, and the pads of the part it works on move along.
// The two thin rows can not show the same: the lower one has any colour of the palette in three strengths, the upper one only red,
// amber, yellow and green in two. So the lower row shows an effect's own colour, the upper one is amber, and green is the dial in
// your hand. Red stays for Record and clipping.
#pragma once
#include <cmath>

#include "ctl/push1.h"
#include "perform/macros.h"

namespace fn::ctl {

inline uint32_t macroColour(perform::Macro m) {
  static constexpr uint32_t c[] = {0xffffff, 0x1457ff, 0xffffff, 0x08e6d9, 0xffffff, 0x8033ff, 0xffffff, 0xff2499,
                                   0xffffff, 0xffb31a, 0xffffff, 0x73ff0a, 0xffffff, 0x0dd966, 0xffffff, 0xbfebff};
  return c[(size_t)m & 15];
}

// the light of its button. row 0 the upper one, 1 the lower
inline uint8_t macroButton(perform::Macro m, bool on, float v, double beat, bool playing, bool held) {
  const int row = (int)m & 1;
  const float x = !on ? .3f : playing ? perform::macroLight(m, beat, v) : 1;
  if (row) {
    const uint8_t c = p1::colorOf(macroColour(m));
    return x > .66f ? p1::shade(c, 0) : x > .4f ? p1::shade(c, 1) : x > .08f ? p1::shade(c, 2) : p1::kOff;
  }
  const uint8_t full = held ? p1::kGreen : p1::kAmber;
  return x > .5f ? full : x > .08f ? (uint8_t)(full - 3) : p1::kOff;  // the dim one of a colour lies three below
}

// how bright the pads of its part stand, 0..1: two steps, and never more than two dips a beat, however fast the effect is.
// So a shape sends few messages (the Push 1 flickers when lights are streamed) and nothing flashes fast over a large area
inline float macroPads(perform::Macro m, float v, double beat) {
  using M = perform::Macro;
  const double b = m == M::Stutter || m == M::Build ? std::floor(beat * 4) / 8 : std::floor(beat * 4) / 4;
  return perform::macroLight(m, b, v) > .4f ? 1.f : .3f;
}

}  // namespace fn::ctl
