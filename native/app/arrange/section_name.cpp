// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "arrange/section_name.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace fn::ui {
namespace {
using Letters = std::vector<std::string>;  // one UTF-8 letter each

Letters lettersOf(const std::string& s) {
  Letters v;
  for (char ch : s) {
    if (((unsigned char)ch & 0xC0) == 0x80 && !v.empty()) v.back() += ch;
    else v.emplace_back(1, ch);
  }
  return v;
}
std::string joined(const Letters& v, size_t n) {
  std::string s;
  for (size_t i = 0; i < n && i < v.size(); ++i) s += v[i];
  return s;
}
std::string lower(std::string s) {
  for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  return s;
}
bool number(const std::string& s) { return !s.empty() && s.size() <= 3 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
// "2", "12", or one capital: the part that tells Verse 2 and Drop B from the others
bool counts(const std::string& s) { return number(s) || (s.size() == 1 && s[0] >= 'A' && s[0] <= 'Z'); }

// how a word is written short, the longest first; none is a single letter
std::vector<std::string> abbreviations(const std::string& word) {
  static const std::pair<const char*, const char*> known[] = {
      {"intro", "Int"}, {"outro", "Out"}, {"verse", "Vrs"}, {"chorus", "Chr"}, {"bridge", "Brg"}, {"build", "Bld"}, {"buildup", "Bld"},
      {"build-up", "Bld"}, {"break", "Brk"}, {"breakdown", "Brk"}, {"drop", "Drp"}, {"section", "Sec"}, {"part", "Pt"}, {"solo", "Solo"},
      {"ending", "End"}, {"interlude", "Intl"}, {"prechorus", "PreC"}, {"pre-chorus", "PreC"}};
  const Letters l = lettersOf(word);
  std::vector<std::string> out;
  std::string s;
  for (auto& [w, a] : known) if (lower(word) == w) s = a;
  if (s.empty()) {  // the first letter and the consonants after it; a word of another alphabet: its first letters
    const bool latin = std::all_of(l.begin(), l.end(), [](const std::string& q) { return q.size() == 1; });
    for (size_t i = 0; i < l.size() && lettersOf(s).size() < 3; ++i)
      if (i == 0 || !latin || !std::strchr("aeiouAEIOU-'.", l[i][0])) s += l[i];
    if (lettersOf(s).size() < 2) s = joined(l, 3);
  }
  for (size_t n = lettersOf(s).size(); n >= 2; --n) out.push_back(joined(lettersOf(s), n));
  return out;
}
}  // namespace

std::string sectionShort(const std::string& name, const std::function<float(const std::string&)>& wide, float room) {
  auto fits = [&](const std::string& s) { return wide(s) <= room; };
  if (name.empty() || room <= 0) return "";
  if (fits(name)) return name;
  std::vector<std::string> words;
  for (size_t i = 0; i < name.size();) {
    const size_t e = std::min(name.find(' ', i), name.size());
    if (e > i) words.push_back(lower(name.substr(i, e - i)) == "and" ? "&" : name.substr(i, e - i));
    i = e + 1;
  }
  if (words.empty()) return "";
  std::string tail;  // the number at the end
  if (words.size() > 1 && counts(words.back())) { tail = " " + words.back(); words.pop_back(); }
  auto first = [&](size_t n) { std::string s; for (size_t i = 0; i < n; ++i) s += (i ? " " : "") + words[i]; return s; };
  if (const std::string s = first(words.size()) + tail; fits(s)) return s;
  const std::string dots = "\xE2\x80\xA6";
  for (size_t n = words.size(); n >= 1; --n) {  // the last word of these cut, then left out
    const Letters l = lettersOf(words[n - 1]);
    const std::string before = n > 1 ? first(n - 1) + " " : "";
    for (size_t k = l.size() - (l.size() > 0); k >= 4; --k)
      if (const std::string s = before + joined(l, k) + dots + tail; fits(s)) return s;
    if (n == 1) break;
    size_t m = n - 1;  // whole words, without an "&" or a colon left hanging
    while (m > 1 && words[m - 1] == "&") --m;
    std::string s = first(m);
    while (s.size() > 1 && std::strchr(":,-/&", s.back())) s.pop_back();
    if (lettersOf(s).size() < 2) continue;
    if (fits(s + dots + tail)) return s + dots + tail;
    if (fits(s + tail)) return s + tail;
  }
  const std::vector<std::string> shorter = abbreviations(words[0]);
  for (const std::string& a : shorter) if (fits(a + tail)) return a + tail;
  if (!tail.empty())
    if (const std::string s = joined(lettersOf(words[0]), 1) + tail.substr(1); fits(s)) return s;  // V2
  return "";
}

}  // namespace fn::ui
