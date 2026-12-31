// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the whole song in the Limiter's picture (28 Dec 2026). What the picture shows of the song it is in, by the
// effect's id: the sections, the measured map and which section the dials are for. rest/limiter_scan.cpp fills it and does what
// a click asks for (act); the picture (fx_pics_limiter.cpp) and the dock only read it. Nothing in it is saved: the settings
// per section are the song's (song/limiter_sections.h), and what the picture shows is kept while the app runs.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "include/core/SkColor.h"
#include "song/limiter_measure.h"
#include "value.h"

namespace fn::dev::lims {

struct Sec {
  std::string id, name;
  SkColor col = 0;
  double a = 0, b = 0;  // 0..1 of the song
  bool off = false;
  double lufs = -120;   // -120 = not measured
};
struct Song {
  std::vector<Sec> secs;
  bool per = false, copying = false;
  std::string sel;                               // the section the dials are for, "" = the whole song
  std::shared_ptr<const song::lim::Input> in;    // null: not measured yet
  song::lim::Map map;
  bool busy = false, old = false;                // it is being measured; the song has changed since
  const Sec* chosen() const { for (auto& s : secs) if (per && s.id == sel) return &s; return nullptr; }
};
Song& of(const std::string& fx);
std::map<std::string, Song>& all();

// how the picture is looked at, one for all Limiters
struct Look { bool map = true, wall = true, marks = true, each = false; int colours = 0; };  // colours: 0 Bass to highs, 1 Loudness, 2 Health, 3 Sections, 4 Grey; each: one colour per stage
Look& look();

// what a click asks for: "learn", "fix", "scan", "per", "off", "copy", "pick" (section), "edge" (section, its new end 0..1; done =
// the mouse let go), "go" (0..1 of the song), "looks" (the menu; at x)
extern std::function<void(const std::string& fx, const char* what, const std::string& section, double v)> act;
extern std::function<double(double beat)> placeOf;  // a beat as 0..1 of the song, -1 = outside

// the section the dials of this effect are for, "" = the whole song; the effect as the song holds it
std::string chosen(const fm::Value& fx);
bool ownKey(const std::string& key);               // a dial (or "alg") that a section can have for itself
fm::Value overlay(const fm::Value& fx);            // the effect with the chosen section's dials in place of the song's, to read
fm::Value apart(const fm::Value& old, const fm::Value& now);  // and back: now's changed dials belong to the chosen section

}  // namespace fn::dev::lims
