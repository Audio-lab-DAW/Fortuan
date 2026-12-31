// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the mice that are connected and the keyboard in use, asked of the system (Settings > Shortcuts > Mouse tools).
// Names and ids are read; only a Logitech receiver is opened, on its own channel (logi_receiver.h). The Mac asks for no permission. UI thread.
#pragma once
#include <vector>

#include "platform/platform.h"

namespace fn::platform {
std::vector<MouseDevice> connectedMice();
KeyboardInfo connectedKeyboard();
std::vector<MouseDevice> connectedKeyboards();
std::vector<MouseDevice> connectedGamepads();
bool europeanKeyboard();  // Mac only: the one typed on last has the key between Shift and Z
}  // namespace fn::platform
