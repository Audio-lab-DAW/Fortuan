// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the windows that ask for a file, a folder, or a name and a place to save. Everything in the app
// that opens the computer's own file window comes here (LinuxWindow in platform/linux/main_linux.cpp).
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace fn { class AppCore; }
namespace fn::ui { class View; }
namespace fn::os {

class Drives;
enum class Ask { Open, Folder, Save };
// suggested: Save's name, or a whole path. done gets nothing when it was cancelled; Save gives one path, and has asked before it
// replaces a file. at: the folder it starts in ("" = the last one, or the one that fits the name)
ui::View* askPlace(AppCore& app, Drives& drives, Ask what, const std::string& suggested, std::function<void(std::vector<std::string>)> done);

}  // namespace fn::os
