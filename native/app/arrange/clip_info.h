// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the facts at the right end of a clip's name strip (Ilja's picks of 26 Dec 2026, TX3 IC2 MO1 LK1 PL0 WN2, and
// CN2 of 27 Dec): its kind, what was changed on it, how long it is, and how many repeats it has. One quiet line in one size and one ink,
// only what was changed in the colour of its kind on a dark chip (his pick CH2 of 28 Dec 2026).
#pragma once
#include <string>

#include "core/ui/view.h"
#include "include/core/SkCanvas.h"

namespace fn::ui {

struct ClipInfo {
  bool midi = false, warp = false, rev = false, pitch = false;
  double gain = 0;     // dB
  double bars = 0;     // the length of the whole clip
  int repeats = 0;     // how many it has, one that is cut counts too; 0 = not repeated
  bool open = false;   // selected or under the pointer: the length shows too
  bool quiet = false;  // a muted clip: no colour on its changes
};

std::string clipBarsText(double bars);   // "4 bars", "1 bar", "6.25 bars"
std::string clipGainText(double db);     // "−3 dB", "" = too little to say

// ends at `right`, its middle at y `mid`. What does not fit in `room` goes: the length first, then the changes, the mark, the count
void drawClipInfo(SkCanvas* c, const Ctx& x, const ClipInfo& i, float right, float mid, float room, SkColor ink);

}  // namespace fn::ui
