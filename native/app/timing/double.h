// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a double worked out from one sung take, without a network. The voice is sung "again": every word a little earlier
// or later, the notes a little beside the first ones, the vibrato on its own, the voice a touch bigger or smaller; S and T stay with
// the lead. Measurements: docs/native-ui/tempo-lineup.md. Pure logic.
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

#include "clipfx/audio.h"
#include "timing/lineup.h"

namespace fn::timing {

struct DoubleSet {
  uint32_t seed = 1;    // another seed = another double
  double tight = 0.6;   // 0 sung freely, 1 as close to the lead as a real double gets
  double loose = 1;     // how much its notes and its vibrato go their own way (0 = the lead's own, 2 = careless)
  double size = 0.25;   // the voice: semitones bigger (below 0) or smaller (above 0)
  double soft = 6;      // S and T this much quieter, dB, so that they are heard once
};
struct Tie { double s = 0, d = 0; Pull::Kind kind = Pull::Word; };  // a place of the lead (its second), and of the double
struct Doubled {
  clipfx::Buf sound;    // as long as the lead's
  std::vector<Tie> ties;
};
Doubled makeDouble(const clipfx::Buf& lead, const DoubleSet& set);

}  // namespace fn::timing
