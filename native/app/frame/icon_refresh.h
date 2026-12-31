// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the computer takes the app's new picture (26 Dec 2026). The Dock and the Windows taskbar keep their own copy
// of an app's icon and go on showing it after an update, some of them until the next login. So whoever puts a version with a
// changed icon in place, the updater or an installer, tells them once: no reinstalling, nothing to type.
#pragma once
#include <string>

namespace fn::frame {

// Once per icon: `settingsDir` remembers which one was shown last. `app` as in update_install.h. `fresh` = nobody used Fortuan
// here before, so there is no old picture. Returns true when it told the system. Takes up to a few seconds: not on the UI thread.
bool refreshIcon(const std::string& app, const std::string& settingsDir, bool fresh = false);

// which picture this build carries, and the part of refreshIcon that decides, for the test
const char* iconId();
bool iconIsNew(const std::string& settingsDir, bool fresh);

}  // namespace fn::frame
