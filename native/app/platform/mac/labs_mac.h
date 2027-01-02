// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (Mac): the window of a Lab (labs/labs.h).
#pragma once
#include <string>

namespace fn::labs { struct LabWindow; }
namespace fn::mac {
bool openLab(const labs::LabWindow& w);  // or brings the open one forward
// a Lab's window by itself (--lab-check): runs the script in it after 4 s, and after 12 s writes lab.png and lab.json (what was heard)
int labCheck(const std::string& settingsDir, const std::string& id, const std::string& out, const std::string& script);
}  // namespace fn::mac
