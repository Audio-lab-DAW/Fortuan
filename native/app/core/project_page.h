// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the top of Settings > Project (Ilja's pick of 31 Dec 2026, "side by side"). Left: this song, one Save
// button (Save as and the rest behind its arrow) and what is worth doing now. Right: the songs to open, pinned ones first.
#pragma once

namespace fn {
class AppCore;
void installProjectPage(AppCore& app);  // puts itself above the rows of the Project page
void removeProjectPage();
}  // namespace fn
