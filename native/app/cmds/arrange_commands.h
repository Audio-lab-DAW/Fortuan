// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task W1-C): the arrangement's newer commands (sections, markers, scenes as a song, bars).
#pragma once
namespace fn {
class AppCore;
namespace cmds {
void installArrangeCommands(AppCore& app);  // before rest::install, after installMoreCommands
}
}  // namespace fn
