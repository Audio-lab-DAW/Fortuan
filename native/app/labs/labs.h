// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Labs, where Ilja picks sounds and designs, inside Fortuan: Settings > Developer > Labs (docs/native-ui/labs.md).
// They are the same pages as on the web, in a window of their own, with every pick the same in all places (labs/lab_folder.h)
// and their sound through Fortuan's own output (core/sound_page.h, takeOutput).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "labs/lab_desk.h"

namespace fn { class AppCore; }

namespace fn::labs {

struct LabWindow {
  std::string id, title, before;            // before: the script put in ahead of the page's own
  std::shared_ptr<LabDesk> desk;            // made anew each time; the window keeps it while it is open
  // where it plays, for the window's title bar; empty functions = this Lab has no sound of its own
  std::function<std::string()> output;
  std::function<std::vector<ui::MenuItem>()> outputs;
  std::function<void(const void* who, std::function<void()> changed)> watch;
};

std::string stepLine(double linkAge);  // under the title: is it in step with the web
void installLabs(AppCore& app);

}  // namespace fn::labs
