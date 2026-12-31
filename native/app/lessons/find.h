// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The search of the ? menu (Ilja, 28 Dec 2026): what somebody types, read the way they mean it. "how do I record my voice"
// finds the vocal tutorial: filler words are dropped, a plural finds its singular, words that mean the same find each
// other, and when nothing matches as typed, one wrong letter in a longer word is let through.
#pragma once
#include <string>
#include <vector>

namespace fn::lessons {

struct Query {
  std::vector<std::vector<std::string>> words;  // every word, each with what else it may be called
  bool empty() const { return words.empty(); }
};
Query readQuery(const std::string& typed);
bool matches(const Query& q, const std::string& text, bool loose);  // loose: one wrong letter in words of 5 or more
// How near a text is when no text has every word: a word in the title counts 2, one only in the text 1. 0 or 1 = not near.
int nearness(const Query& q, const std::string& title, const std::string& text);
// The words as they may be sent to the makers: lower case, 80 letters at most, without mail addresses, paths and long
// numbers. "" = nothing that may be sent.
std::string safeWords(const std::string& typed);

}  // namespace fn::lessons
