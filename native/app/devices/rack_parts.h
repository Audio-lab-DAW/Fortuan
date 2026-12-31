// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the chains of a Rack hear when its sound is split (30 Dec 2026). The names and which chain takes which part,
// for the Rack's picture (fx_pics7.cpp) and its window (rest/racks.cpp). The sound: native/engine/core/rack_split.h.
#pragma once
#include <string>
#include <vector>

#include "json.h"

namespace fn::dev::racks {

inline const std::vector<const char*>& partNames(const std::string& split) {
  static const std::vector<const char*> none, two = {"Lows", "Highs"}, three = {"Lows", "Middle", "Highs"}, ms = {"Middle", "Sides"}, lr = {"Left", "Right"}, hits = {"Hits", "Tails"};
  return split == "two" ? two : split == "three" ? three : split == "ms" ? ms : split == "lr" ? lr : split == "hits" ? hits : none;
}
// the part a chain hears, -1: all of it. A chain that does not say takes the next one in turn, as in the engine (Split::partOf)
inline int partOf(const fm::Value& chain, size_t i, size_t parts) {
  if (!parts) return -1;
  const std::string to(chain.get("to").str());
  if (to == "all") return -1;
  if (to.size() == 1 && to[0] >= '1' && to[0] < '1' + (int)parts) return to[0] - '1';
  return (int)(i % parts);
}
inline fm::Value partValue(int part) { return fm::Value::str(part < 0 ? std::string("all") : std::to_string(part + 1)); }
// the first part that no chain hears, -1: every part has one
inline int freePart(const fm::Value& ch, size_t parts) {
  for (size_t k = 0; k < parts; ++k) {
    bool taken = false;
    for (size_t i = 0; i < ch.size(); ++i) { const int q = partOf(ch.at(i), i, parts); taken |= q < 0 || q == (int)k; }
    if (!taken) return (int)k;
  }
  return -1;
}
// every chain says which part is its own: before one is taken out, or the others would move on to another part
inline fm::Value pinned(const fm::Value& ch, size_t parts) {
  if (!parts) return ch;
  std::vector<fm::Value> xs;
  for (size_t i = 0; i < ch.size(); ++i) xs.push_back(fm::objWith(ch.at(i), fm::key("to"), partValue(partOf(ch.at(i), i, parts))));
  return fm::makeArr(std::move(xs));
}

}  // namespace fn::dev::racks
