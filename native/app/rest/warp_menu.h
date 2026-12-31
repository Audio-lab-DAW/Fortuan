// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: from a warp marker on, a clip that leads the song tempo, and warps that stay with their recording
// (docs/native-ui/warp-kinds.md).
#pragma once
#include <string>
#include <vector>

#include "core/ui/widgets.h"

namespace fn {
class AppCore;
}
namespace fn::rest {
std::vector<ui::MenuItem> markerItems(AppCore& app, const std::string& id, double s);  // the marker at this second of the recording
bool beatsFrom(AppCore& app, const std::string& id, double s);   // listens on a worker, then sets a marker on every beat after it
void leadTempo(AppCore& app, const std::string& id);              // the clip leads the song tempo, or no longer
void installWarpMenu(AppCore& app);
}  // namespace fn::rest
