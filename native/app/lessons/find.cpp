// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "lessons/find.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace fn::lessons {

namespace {
std::string small(const std::string& s) {
  std::string o = s;
  for (char& c : o) c = (char)std::tolower((unsigned char)c);
  return o;
}

std::vector<std::string> tokens(const std::string& s) {
  std::vector<std::string> v;
  std::string w;
  for (unsigned char c : small(s) + " ") {
    if (std::isalnum(c) || c >= 128 || c == '#') w += (char)c;
    else if (c != '\'') { if (!w.empty()) v.push_back(w); w.clear(); }
  }
  return v;
}

// words that mean the same here; a word finds every other word of its line
const std::vector<std::vector<std::string>>& same() {
  static const std::vector<std::vector<std::string>> s = {
      {"voice", "vocal", "sing", "singing", "mic", "microphone"}, {"volume", "loud", "louder", "loudness", "level", "gain"},
      {"delay", "echo"}, {"autotune", "tune", "tuning", "pitch"}, {"drum", "beat", "rhythm"}, {"export", "bounce", "render", "mp3", "wav"},
      {"tempo", "bpm", "speed"}, {"chord", "harmony"}, {"song", "project", "track"}, {"cut", "split", "slice", "trim"},
      {"duck", "ducking", "sidechain", "pumping"}, {"repeat", "loop"}, {"keyboard", "key", "shortcut"}, {"synth", "instrument"},
      {"copy", "duplicate"}, {"delete", "remove", "erase"}, {"stem", "unmix", "separate"}, {"theme", "colour", "color", "dark"}};
  return s;
}

bool oneOff(const std::string& a, const std::string& b) {  // one letter changed, missing, added, or two swapped
  if (a == b) return true;
  const size_t n = a.size(), m = b.size();
  if (n > m + 1 || m > n + 1) return false;
  size_t i = 0;
  while (i < n && i < m && a[i] == b[i]) ++i;
  if (n == m) return a.substr(i + 1) == b.substr(i + 1) || (i + 1 < n && a[i] == b[i + 1] && a[i + 1] == b[i] && a.substr(i + 2) == b.substr(i + 2));
  return n > m ? a.substr(i + 1) == b.substr(i) : a.substr(i) == b.substr(i + 1);
}
}  // namespace

Query readQuery(const std::string& typed) {
  static const std::set<std::string> filler = {"a", "an", "and", "are", "can", "do", "does", "for", "get", "how", "i", "in", "is", "it", "make", "me", "my", "of",
                                               "on", "one", "or", "the", "this", "to", "want", "what", "where", "with", "you", "your", "some", "use", "add",
                                               "we", "be", "if", "so", "at", "by", "from", "that", "there", "like", "please", "could", "should", "would", "need",
                                               "when", "while", "something", "when", "does", "will", "way", "them", "its", "all"};
  std::vector<std::string> all = tokens(typed), kept;
  for (auto& w : all) if (!filler.count(w)) kept.push_back(w);
  if (kept.empty()) kept = all;  // only filler: then that is what is looked for
  Query q;
  for (std::string w : kept) {
    if (w.size() > 3 && w.back() == 's' && w[w.size() - 2] != 's') w.pop_back();  // drums finds drum
    std::vector<std::string> alts = {w};
    for (auto& line : same())
      if (std::find(line.begin(), line.end(), w) != line.end())
        for (auto& o : line) if (o != w) alts.push_back(o);
    q.words.push_back(std::move(alts));
  }
  return q;
}

bool matches(const Query& q, const std::string& text, bool loose) {
  if (q.empty()) return false;
  const std::string l = small(text);
  const std::vector<std::string> in = tokens(text);
  for (auto& alts : q.words) {
    bool found = false;
    for (size_t i = 0; i < alts.size() && !found; ++i) {
      const std::string& w = alts[i];
      // what was typed counts anywhere in a word ("verb" finds Reverb); another word for it only where a word begins
      if (i == 0) found = l.find(w) != std::string::npos;
      else for (auto& t : in) if (t.rfind(w, 0) == 0) { found = true; break; }
    }
    if (!found && loose && alts[0].size() >= 5)
      for (auto& t : in) if (oneOff(alts[0], t)) { found = true; break; }
    if (!found) return false;
  }
  return true;
}

int nearness(const Query& q, const std::string& title, const std::string& text) {
  const std::vector<std::string> head = tokens(title), body = tokens(text);
  int n = 0;
  for (auto& alts : q.words) {
    auto in = [&](const std::vector<std::string>& v) {
      for (auto& w : alts)
        if (w.size() >= 3)
          for (auto& t : v) if (t.rfind(w, 0) == 0) return true;
      return false;
    };
    n += in(head) ? 2 : in(body) ? 1 : 0;
  }
  return n >= 2 ? n : 0;
}

std::string safeWords(const std::string& typed) {
  std::istringstream in(small(typed));
  std::string part, out;
  while (in >> part) {
    if (part.find_first_of("@/\\:") != std::string::npos || part.find("www.") != std::string::npos) continue;
    if (std::count_if(part.begin(), part.end(), [](unsigned char c) { return std::isdigit(c); }) >= 5) continue;
    if (out.size() + part.size() + 1 > 80) continue;
    out += (out.empty() ? "" : " ") + part;
  }
  return out.size() >= 3 ? out : "";
}

}  // namespace fn::lessons
