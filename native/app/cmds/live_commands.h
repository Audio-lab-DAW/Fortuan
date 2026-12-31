// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Live's commands (song/live_play.h). Keys, menus, the Push and the tests all go through these.
#pragma once

namespace fn {
class AppCore;
namespace cmds {
void installLiveCommands(AppCore& app);  // nothing while fn::partsLive is false
}
}  // namespace fn
