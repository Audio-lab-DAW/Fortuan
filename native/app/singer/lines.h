// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what a Vocal's singers (the lead, doubles, harmonies, answers) have to sing, cut into lines for a singing network (28 Dec 2026, wave 2 of the vocals). Made from the
// score the engine gets (model/vocals.h, "vs") by the engine's own reader (instruments/vox.h, Choir), so a part here is a part there. Nothing here knows which network it is.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "singer/shape.h"
#include "singer/soulx_score.h"
#include "song/tempo.h"
#include "value.h"

namespace fn::singer {

struct Line {
  std::string who;          // a person of singing/tune.h
  uint32_t seed = 1;        // another take is another number
  std::vector<Syl> notes;   // with a rest in front and behind
  double at = 0;            // engine beat of its first sample
  double from = 0, to = 0;  // engine beats: its first note, and where its last one stops
  int part = 0;             // which singer (Choir::parts)
  bool lead = true;
  double beat = 0, end = 0; // song beats: its first note, and where the last one stops
  std::vector<std::pair<float, float>> loud;  // seconds, how loud the note there is meant: 0.4 to 1
  std::vector<Shape> shapes;                  // what someone changed about its pitch; empty = sung freely
  Swing swing;                                // the singer's own
  double seconds() const;
  // the same words, notes, lengths, singer and take, and the same changes: the same key. free: as if nothing was changed
  std::string key(const std::string& network, bool free = false) const;

  // given to the network with a changed line (keeper.h): the pitch to follow, and the file of the line as it was sung freely
  Curve along;
  std::string first;
};

// inst: a Vocal of an engine scene, before the tempo changes are put onto the engine's line (song/tempo.h)
std::vector<Line> linesOf(const fm::Value& inst, const song::TempoMap& tempo);

}  // namespace fn::singer
