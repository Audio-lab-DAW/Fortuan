// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a Studio One song (.song) into the neutral project of foreign.h.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

bool isStudioOneProject(const std::string& path);  // by its name
// deep false: only what a list of its tracks needs
bool readStudioOne(const std::string& path, Project& out, std::string& err, bool deep = true);

}  // namespace fn::imports
