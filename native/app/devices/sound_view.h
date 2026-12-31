// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the sound picture of an effect (Ilja, 29 and 30 Dec 2026: sharp filled waves, never rows of bars). In place of
// the device's own picture it draws the last seconds of sound at the device, left to right in time, the newest at the right:
// grey is what goes in and comes out alike, blue what the effect adds, amber what it takes away. While Delta is heard it draws
// the difference itself, as the engine plays it. What it knows of the sound comes with the device's level (ChainSlot::Scope).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "include/core/SkColor.h"
#include "include/core/SkRect.h"

class SkCanvas;

namespace fn::dev {

struct PicArgs;

class SoundView {
 public:
  static constexpr int kPoints = 750;  // about four seconds
  static constexpr SkColor kSame = 0xffaeb2ba, kAdded = 0xff4c8dff, kTaken = 0xffe8af56;  // colour: the picture is dark in every theme
  // a report: how many points there have been, then the last of them {in lowest, in highest, out lowest, out highest}.
  // True: the picture changed (nothing does while there is silence all over it)
  bool feed(const std::vector<float>& report);
  void clear();
  bool heard() const { return fLoud > 0; }  // some sound stands in it
  int points() const { return (int)fAt.size(); }
  float top() const;                        // the highest point of both waves, 0..
  void paint(SkCanvas* c, const SkRect& r, const PicArgs& a, bool delta, float louder) const;

 private:
  std::vector<std::array<float, 4>> fAt;  // the oldest first
  long long fSeen = -1;
  int fLoud = 0;                          // how many of the points are not silent
};

}  // namespace fn::dev
