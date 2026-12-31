// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the small moving pictures of the tutorials, one for each action (Ilja's pick of 28 Dec 2026: "the hand does it").
// A picture is 186 x 106 points, drawn from the theme's colours: p runs from 0 to 1, a hand comes, does it, and the result stands.
#pragma once
#include <string>

#include "core/ui/view.h"

namespace fn::lessons {

constexpr float kPicW = 186, kPicH = 106;
constexpr double kPicRest = .9;  // the moment that says most: what it shows while it stands
bool hasPic(const std::string& check);
void drawPic(SkCanvas* c, const ui::Ctx& x, const std::string& check, double p, float pixels);

}  // namespace fn::lessons
