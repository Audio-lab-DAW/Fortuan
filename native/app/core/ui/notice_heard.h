// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: who wants to know that a notice was shown (the bell on the top row rings, the list of messages keeps it).
#pragma once
#include <functional>
#include <string>

namespace fn::ui {
constexpr int kMustSee = 4;  // a notice's kind: an error that must not be missed, such as a song that could not be saved
inline std::function<void(const std::string& text, int kind)> noticeHeard;
}  // namespace fn::ui
