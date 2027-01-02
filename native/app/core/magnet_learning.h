// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "engine/core/magnet_learning.h"
#include "frame/json.h"
#include <map>
#include <string>
#include <utility>
#include <tuple>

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
  using Key = std::tuple<std::string, std::string, uint32_t>; // project, track, input
  Score score(const Key& key) const {
    const auto at = fScores.find(key);
    return at == fScores.end() ? Score{} : at->second;
  }
  bool feedback(const Key& key, int direction) {
    const auto& [project, track, player] = key;
    if (project.empty() || track.empty() || !player) return false;
    Score next = score(key);
    if (!next.add(direction)) return false;
    if (next.evidence) fScores[key] = next;
    else reset(key);
    return true;
  }
  bool reset(const Key& key) { return fScores.erase(key) != 0; }
  void firstSave(const std::string& from, const std::string& to) {
    for (auto it = fScores.begin(); it != fScores.end();) {
      const auto& [project, track, player] = it->first;
      if (project != from) { ++it; continue; }
      fScores[{to, track, player}] = it->second;
      it = fScores.erase(it);
    }
  }
  void read(const frame::Json& data) {
    fScores.clear();
    for (const auto& entry : data.a) {
      const auto project = entry.get("project"), track = entry.get("track");
      const double player = entry.getNum("player"), score = entry.getNum("score");
      if (project.empty() || track.empty() || !(player >= 1 && player <= UINT32_MAX) || !(score >= 1 && score <= Score::limit)) continue;
      if (player != (uint32_t)player || score != (int)score) continue;
      fScores[{project, track, (uint32_t)player}] = {(int)score};
    }
  }
  frame::Json write() const {
    auto data = frame::Json::array();
    for (const auto& [key, score] : fScores) {
      const auto& [project, track, player] = key;
      if (project.rfind("unsaved:", 0) == 0) continue;
      auto entry = frame::Json::object();
      entry.set("project", project).set("track", track).set("player", (double)player).set("score", score.evidence);
      data.push(std::move(entry));
    }
    return data;
  }
  const auto& scores() const { return fScores; }

 private:
  std::map<Key, Score> fScores;
};

inline int magnetUndoDirection(bool wasOn, std::string_view was, bool on, std::string_view now, MagnetLearning::Strength learned,
                               al::magnet::Mode before, al::magnet::Mode after) {
  using Strength = MagnetLearning::Strength;
  if (!al::magnet::learnsIn(before) || !al::magnet::learnsIn(after)) return 0;
  if (wasOn != on) return on ? 1 : -1;
  if (!on || was == now) return 0;
  auto strength = [learned](std::string_view name) {
    if (name == "gentle") return Strength::Gentle;
    if (name == "firm") return Strength::Firm;
    if (name == "strict") return Strength::Strict;
    return learned;
  };
  const auto prior = strength(was), next = strength(now);
  return (next > prior) - (next < prior);
}

} // namespace fn::song
