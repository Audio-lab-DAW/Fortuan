// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// see lang.h
#include "core/lang.h"

#include <atomic>
#include <unordered_map>
#include <array>

namespace fn::lang {
namespace {

const char* const kCodes[] = {"nl", "es", "de", "fr"};
std::atomic<int> current{-1};  // -1 = English

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  return s;
}

// a-z and the accented letters of these four languages (UTF-8 C3 A0..BE, but not the division sign)
std::string upper(std::string s) {
  for (size_t i = 0; i < s.size(); ++i) {
    const auto c = (unsigned char)s[i];
    if (c >= 'a' && c <= 'z') s[i] = (char)(c - 32);
    if (c == 0xC3 && i + 1 < s.size()) {
      const auto d = (unsigned char)s[++i];
      if (d >= 0xA0 && d <= 0xBE && d != 0xB7) s[i] = (char)(d - 32);
    }
  }
  return s;
}

bool capitals(const std::string& s) {
  int big = 0;
  for (char c : s) {
    if (c >= 'a' && c <= 'z') return false;
    big += c >= 'A' && c <= 'Z';
  }
  return big > 1;
}

const std::unordered_map<std::string, std::array<const char*, 4>>& table() {
  static const auto t = [] {
    const char* const rows[][5] = {
#include "core/lang_words.inc"
    };
    std::unordered_map<std::string, std::array<const char*, 4>> m;
    for (const auto& r : rows) m.emplace(lower(r[0]), std::array<const char*, 4>{r[1], r[2], r[3], r[4]});
    return m;
  }();
  return t;
}

}  // namespace

bool set(const std::string& code) {
  int n = -1;
  for (int i = 0; i < 4; ++i)
    if (code == kCodes[i]) n = i;
  return current.exchange(n) != n;
}

std::string shown(const std::string& english) {
  const int n = current.load(std::memory_order_relaxed);
  if (n < 0 || english.empty()) return english;
  std::string word = english, end;
  for (const char* tail : {"\xE2\x80\xA6", "..."}) {
    const std::string t = tail;
    if (word.size() > t.size() && word.compare(word.size() - t.size(), t.size(), t) == 0) {
      word.resize(word.size() - t.size());
      end = t;
      break;
    }
  }
  const auto it = table().find(lower(word));
  if (it == table().end()) return english;
  const std::string out = it->second[n];
  return (capitals(word) ? upper(out) : out) + end;
}

}  // namespace fn::lang
