// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the living picture in the cap of a big dial (Ilja's pick, 30 Dec 2026: "The dial's own cap draws what it does
// and changes as you turn"). Only where the picture is true whatever the sound is; every other big dial keeps its pointer.
// It is a drawing of the value, not a meter: it is drawn with the dial and costs nothing while the dial stands still.
#pragma once
#include "include/core/SkColor.h"
#include "include/core/SkPoint.h"

class SkCanvas;

namespace fn::ui {

enum class CapPic {
  None,
  Cut,      // a hit: what is louder than the value goes (a threshold, a ceiling)
  Open,     // a hit: only what is louder than the value stays (a gate)
  Louder,   // a wave that grows
  Drive,    // a round wave that gets flat tops
  Filter,   // the curve of a low-pass: it closes to the left
  Repeats,  // an echo's repeats, each smaller than the one before
  Fall,     // how long a sound rings on
  Rate,     // more waves in the same time
  Swing,    // how far a wave goes up and down
};

// o: the middle of the cap, r: its radius, v: the value 0..1, on: the device's colour, off: what is taken away
void drawCapPic(SkCanvas* c, CapPic pic, SkPoint o, float r, float v, SkColor on, SkColor off);

}  // namespace fn::ui
