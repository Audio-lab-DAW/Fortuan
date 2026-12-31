// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A section's name in the room it has (Ilja, 31 Dec 2026: "it should smartly shorten or cut off ... It shouldn't just say one
// letter"): the whole name, then "&" for "and", then whole words, then the word cut with … while four letters stay, then an
// abbreviation (Build = Bld, Breakdown = Brk). A number at the end always stays (Verse 2 = Vrs 2 = V2). Never one letter
// alone: with less room than that there is no name.
#pragma once
#include <functional>
#include <string>

namespace fn::ui {
std::string sectionShort(const std::string& name, const std::function<float(const std::string&)>& wide, float room);
}  // namespace fn::ui
