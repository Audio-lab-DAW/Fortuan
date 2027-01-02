// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: the pointer of Settings > System > Pointer look for other programs, as a theme in X's own form (Xcursor).
#pragma once
#include <string>

#include "core/pointers.h"

namespace fn::os {
std::string pointerThemeDir();  // ~/.icons/Fortuan
bool writePointerTheme(const PointerLook& l, const std::string& dir);  // with the system's own look: it is taken away. Any thread
void usePointerTheme();         // programs that start from now on use it
}  // namespace fn::os
