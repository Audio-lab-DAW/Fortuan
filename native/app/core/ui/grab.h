// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: where two things that can be grabbed meet (docs/native-ui/arrangement.md, "Where two grab zones meet").
#pragma once

namespace fn::ui {

constexpr float kGrabHold = 1.5f;  // what has the pointer keeps it this many points past the border, so nothing flickers

// of two lines the nearer one, the first where both are as near. held: 1 / 2 = the first / second one has the pointer, 0 = neither
inline bool firstTakes(float toFirst, float toSecond, int held) {
  return toFirst - toSecond <= 2 * (held == 1 ? kGrabHold : held == 2 ? -kGrabHold : 0);  // a step is one more from one and one less from the other
}

}  // namespace fn::ui
