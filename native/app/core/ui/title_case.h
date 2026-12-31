// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Title Case for menu entries and headings (Ilja's pick CS2, 26 Dec 2026). The code keeps sentence case; a menu row
// paints what the table says. Only the app's own words are in the table, so a name the user typed stays as typed.
#pragma once
#include <cctype>
#include <string>
#include <unordered_map>

namespace fn::ui {

inline std::string menuCaps(const std::string& s) {
  static const std::unordered_map<std::string, std::string> table = {
#include "menu_caps.inc"
  };
  if (auto it = table.find(s); it != table.end()) return it->second;
  // an entry joined from pieces: the longest known start, and a known end after a number or such a start
  std::string out = s;
  size_t start = 0;
  for (const auto& [from, to] : table)
    if (from.back() == ' ' && from.size() > start && from.size() == to.size() && s.rfind(from, 0) == 0) {
      out.replace(0, to.size(), to);
      start = from.size();
    }
  for (const auto& [from, to] : table) {
    if (from.front() != ' ' || from.size() > s.size() || s.compare(s.size() - from.size(), from.size(), from) != 0) continue;
    const size_t at = s.size() - from.size();
    if (start || (at && std::isdigit(static_cast<unsigned char>(s[at - 1])))) out.replace(at, from.size(), to);
  }
  return out;
}

}  // namespace fn::ui
