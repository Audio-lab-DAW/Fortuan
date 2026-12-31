// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what someone changed about the way a line is sung (30 Dec 2026): a slide or a vibrato turned up or down, a pitch drawn by
// hand. Everything else stays as the singer sang it: the changes go onto the pitch measured in the finished line (pitch.h), and only a
// changed line is sung again along the result. Ilja, 29 Dec 2026: a line sung freely sounds best, one sung along a made-up curve robotic.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "singer/pitch.h"

namespace fn::singer {

struct Shape {                  // of one note
  double from = 0, to = 0;      // seconds of the line
  int pitch = 60;               // MIDI
  double slide = 1, vibrato = 1;  // 1 = as sung, 0 = none, 2 = twice as much
  std::vector<std::pair<float, float>> drawn;  // 0..1 of the note, semitones from it: this instead of what was sung there
  bool changes() const { return slide != 1 || vibrato != 1 || !drawn.empty(); }
  std::string text() const;     // for the line's key
};
struct Swing { double semis = .4, rate = 5.5; };  // how this singer swings, where a vibrato is asked for and none was sung

Curve shaped(const Curve& sung, const std::vector<Shape>& shapes, const Swing& own);

}  // namespace fn::singer
