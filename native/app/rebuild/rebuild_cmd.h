// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the command "Rebuild Song from Audio…" (Settings > Developer), the app's side of rebuild.h.
#pragma once
#include <string>

#include "rebuild/rebuild.h"

namespace fn {
class AppCore;
}

namespace fn::rebuild {
void install(AppCore& app);
// The plan as a new song in a tab of its own: audio tracks that add up to the file, the notes on muted instrument tracks,
// sections, tempo. "" = done; else why not.
std::string build(AppCore& app, const Plan& P, double sr);
}  // namespace fn::rebuild
