// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "engine/core/magnet_learning.h"
#include "frame/json.h"
#include <map>
#include <string>
#include <utility>

namespace fn::song {

struct MagnetInput {
  uint32_t player = 0;
  bool canReject = false;
  // One signal per input per bypass gesture, even if a chord has many notes.
  bool observe(uint32_t source, bool corrected, uint16_t bypass) {
    if (!source) return false;
    if (source != player || bypass) canReject = false;
    player = source;
    canReject = canReject || corrected;
    if (!bypass) return false;
    return std::exchange(fBypasses[source], bypass) != bypass;
  }
 private:
  std::map<uint32_t, uint16_t> fBypasses;
};

// Local preferences, excluded from projects and settings backups.
class MagnetLearning {
 public:
  using Strength = al::magnet::Strength;
  using Score = al::magnet::LearningScore;
  using Key = std::pair<std::string, uint32_t>;
  Score score(const Key& key) const {
    const auto at = fScores.find(key);
    return at == fScores.end() ? Score{} : at->second;
  }
  bool feedback(const Key& key, int direction) {
    if (key.first.empty() || !key.second) return false;
    Score next = score(key);
    if (!next.add(direction)) return false;
    if (next.evidence) fScores[key] = next;
    else reset(key);
    return true;
  }
  bool reset(const Key& key) { return fScores.erase(key) != 0; }
  void read(const frame::Json& data) {
    fScores.clear();
    for (const auto& entry : data.a) {
      const auto track = entry.get("track");
      const double player = entry.getNum("player"), score = entry.getNum("score");
      if (track.empty() || !(player >= 1 && player <= UINT32_MAX) || !(score >= 1 && score <= Score::limit)) continue;
      if (player != (uint32_t)player || score != (int)score) continue;
      fScores[{track, (uint32_t)player}] = {(int)score};
    }
  }
  frame::Json write() const {
    auto data = frame::Json::array();
    for (const auto& [key, score] : fScores) {
      auto entry = frame::Json::object();
      entry.set("track", key.first).set("player", (double)key.second).set("score", score.evidence);
      data.push(std::move(entry));
    }
    return data;
  }
  const auto& scores() const { return fScores; }

 private:
  std::map<Key, Score> fScores;
};

inline int magnetUndoDirection(bool wasOn, std::string_view was, bool on, std::string_view now, MagnetLearning::Strength learned) {
  using Strength = MagnetLearning::Strength;
  if (wasOn != on) return on ? 1 : -1;
  if (!on || was == now) return 0;
  auto strength = [learned](std::string_view name) {
    if (name == "gentle") return Strength::Gentle;
    if (name == "firm") return Strength::Firm;
    if (name == "strict") return Strength::Strict;
    return learned;
  };
  const auto before = strength(was), after = strength(now);
  return (after > before) - (after < before);
}

} // namespace fn::song
