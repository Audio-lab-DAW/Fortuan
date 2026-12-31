// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how a singer of a Vocal is named and coloured, the same in the Vocal window and in the Mixer.
#pragma once
#include <string>
#include <vector>

#include "core/ui/theme.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRect.h"
#include "song/vocals.h"

namespace fn::vocal {
const char* singerName(const std::string& kind);                     // "Lead", "Double", "Higher" ...
std::vector<std::string> singerNames(const std::vector<song::vocals::Singer>& crew);  // of each in turn; one more of a kind has its number: "Double", "Double 2"
SkColor singerColor(const ui::Theme& t, const std::string& kind);
void micIcon(SkCanvas* c, const SkRect& r, SkColor col);
}  // namespace fn::vocal
