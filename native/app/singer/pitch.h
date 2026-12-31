// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the pitch a voice really sang, every 20 ms (30 Dec 2026). The notes are known, so it is looked for around them and never
// lands an octave off. Used by fortuan-singer: for the line the Vocal window shows, and for singing a line again along a changed one.
#pragma once
#include <vector>

#include "singer/soulx_score.h"

namespace fn::singer {

// one number for each frame of SoulX (soulx::kHop samples), measured at its middle: a pitch in MIDI cents (6000 = middle C), 0 = no pitch there
using Curve = std::vector<int>;
Curve pitchOf(const std::vector<float>& wav, const std::vector<Syl>& notes);

// MIDI cents <-> Hz, 0 stays 0
float hzOf(int cents);

}  // namespace fn::singer
