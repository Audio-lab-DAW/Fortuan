// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a line that was sung again along a changed pitch, put into the one that was sung freely: only what was changed is new.
#pragma once
#include <vector>

#include "singer/pitch.h"

namespace fn::singer {

// first, again: the two sounds, as long as each other. was, now: their pitches. Goes over from one to the other where both are silent or
// swing alike, close to the changed stretch
std::vector<float> graft(const std::vector<float>& first, const std::vector<float>& again, const Curve& was, const Curve& now);

}  // namespace fn::singer
