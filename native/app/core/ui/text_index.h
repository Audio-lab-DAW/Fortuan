// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: places in a UTF-8 text, shared by the text fields (widgets.cpp, text_area.cpp): the character and the word
// before or after a place, and the same place counted in UTF-16 units.
#pragma once
#include <algorithm>
#include <string>

namespace fn::ui {

// UTF-8 byte index <-> UTF-16 unit index (Skia paragraph positions are UTF-16)
inline size_t u8to16(const std::string& s, size_t i8) {
  size_t n = 0;
  for (size_t i = 0; i < i8 && i < s.size();) {
    unsigned char ch = (unsigned char)s[i];
    size_t len = ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
    n += len == 4 ? 2 : 1;
    i += len;
  }
  return n;
}
inline size_t u16to8(const std::string& s, size_t i16) {
  size_t n = 0, i = 0;
  while (i < s.size() && n < i16) {
    unsigned char ch = (unsigned char)s[i];
    size_t len = ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
    n += len == 4 ? 2 : 1;
    i += len;
  }
  return std::min(i, s.size());
}
inline size_t prevChar(const std::string& s, size_t i) {
  if (!i) return 0;
  --i;
  while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) --i;
  return i;
}
inline size_t nextChar(const std::string& s, size_t i) {
  if (i >= s.size()) return s.size();
  ++i;
  while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
  return i;
}
inline size_t wordLeft(const std::string& s, size_t i) {
  while (i > 0 && s[i - 1] == ' ') --i;
  while (i > 0 && s[i - 1] != ' ') --i;
  return i;
}
inline size_t wordRight(const std::string& s, size_t i) {
  while (i < s.size() && s[i] == ' ') ++i;
  while (i < s.size() && s[i] != ' ') ++i;
  return i;
}

}  // namespace fn::ui
