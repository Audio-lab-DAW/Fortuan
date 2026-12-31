// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A song's plug-in on this computer (Song::plugPlace, plug::PluginHost::place).
#pragma once
#include <string>

namespace fn::song {
struct PlugPlace { std::string path, maker; bool here = true; };
}
