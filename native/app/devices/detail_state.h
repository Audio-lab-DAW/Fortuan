// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what a Detail device's picture knows of its render (31 Dec 2026), by the effect's id. rest/detail_run.cpp asks the
// engine and fills it; the picture (fx_pics_detail.cpp) only reads it. Nothing in it is saved.
#pragma once
#include <map>
#include <string>

namespace fn::dev::detail {
struct State {
  bool recorded = false, recording = false, playing = false;  // its input is there; it is being recorded; the song plays, so it waits
  double ready = 0;                                           // 0..1 of the song rendered with the dials as they stand
  std::string why;                                            // why there is no render, in the engine's words
  bool operator==(const State& o) const { return recorded == o.recorded && recording == o.recording && playing == o.playing && ready == o.ready && why == o.why; }
};
inline std::map<std::string, State>& states() { static std::map<std::string, State> m; return m; }
inline std::string words(const State& s) {
  if (s.recorded) return s.ready >= 1 ? "Rendered" : "Rendering " + std::to_string((int)(s.ready * 100)) + " %";
  if (s.recording) return "Recording input";
  if (s.why == "silent" || s.why == "no clips") return "No input";
  if (s.why == "too long") return "Bypassed: song too long";
  if (!s.why.empty()) return "Bypassed: " + s.why;
  return s.playing ? "Bypassed, renders after Stop" : "Bypassed until rendered";
}
}  // namespace fn::dev::detail
