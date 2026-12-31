// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the mark of a clip that turns around (Ilja's pick BN1, 27 Dec 2026): two arrows at the right end of its name.
// A bounced clip has its audio in front and what it was made from behind it; a click shows the other side (song/turn.cpp).
// Part of the clip's picture, nothing here runs by itself (docs/perf/cpu-rules.md).
#pragma once
#include "include/core/SkCanvas.h"
#include "include/core/SkRect.h"

namespace fn::song { struct Clip; }
namespace fn::ui {
struct TurnMark {
  // where it is on this clip, empty = it has no other side or is too small for the mark (whole = with all its repeats)
  static SkRect of(const song::Clip& c, const SkRect& whole);
  static void draw(SkCanvas* c, const SkRect& mark, SkColor chip, SkColor ink);
};
}  // namespace fn::ui
