// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a small pattern matcher for the assistant's sentences (std::regex is slow, large, and throws, which the
// browser build cannot). The JavaScript subset the rules use: | ( ) (?: ) (?! ) (?= ) [a-z] [^a-z] . ? * + {m,n} ^ $ \b \w \d \s
// and lazy quantifiers. Patterns are compiled once and kept. UI thread only.
#pragma once
#include <string>
#include <vector>

namespace fn::ai {

using RxGroups = std::vector<std::string>;  // [0] the whole match, [n] group n ("" = not taken)

bool rx(const std::string& s, const char* pattern);                      // found anywhere in s
bool rx(const std::string& s, const char* pattern, RxGroups& groups);
std::string rxErase(const std::string& s, const char* pattern);          // every match taken out

}  // namespace fn::ai
