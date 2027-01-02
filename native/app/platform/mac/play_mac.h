// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on the Mac: a gaming keypad's own buttons and game controllers (ctl/playable.h).
#pragma once
#include <functional>

#include "platform/platform.h"

namespace fn::platform {
// A Razer keypad types keys. Made its own, macOS itself sends other keys from that one device (hidutil: no permission and
// nothing installed), and only while Fortuan is in front.
bool canOwnKeypad(const MouseDevice& d);
void ownKeypad(const MouseDevice& d, bool own);
void keypadFront(bool front, bool quitting = false);
int keypadButton(unsigned short keyCode);  // 0..23 while a keypad is its own, else -1

// buttons of every game controller, 0..15 (ctl/playable.h), on the main thread
void watchPads(bool on, std::function<void(int button, bool down, float value)> pressed);
}  // namespace fn::platform
