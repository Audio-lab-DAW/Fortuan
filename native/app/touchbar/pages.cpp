// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the pages of the touch strip by name, and what several of them share: may a finger move the song now, and the
// jump that waits for the next bar (Ilja's pick DG2, 26 Dec 2026: the music never stumbles).
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "ctl/model.h"
#include "touchbar/page.h"

namespace fn::tbar {

const char* pageName(Kind k) {
  static constexpr const char* kName[kKinds] = {"Song", "Volumes", "Launch", "Device", "Presets", "Stage", "Notes"};
  return kName[(int)k];
}
std::unique_ptr<Page> makePage(Kind k, const App& a) {
  switch (k) {
    case Kind::Volumes: return volumesPage(a);
    case Kind::Launch: return launchPage(a);
    case Kind::Device: return devicePage(a);
    case Kind::Presets: return presetsPage(a);
    case Kind::Stage: return stagePage(a);
    case Kind::Notes: return notesPage(a);
    default: return songPage(a);
  }
}

bool isLive(const App& a) { return a.arr->livePlay().on() || (a.arr->song() && a.arr->song()->liveOn); }
bool onlyShows(const App& a) { return !a.arr->song() || isLive(a) || (a.recording && a.recording()); }

int barsLeft(const App& a, double end) {
  const double b = std::max(0.0, a.m->beat());
  return b >= end ? 0 : a.m->barAt(end - 1e-4).bar - a.m->barAt(b + 1e-6).bar + 1;
}

std::string leftWords(const App& a, bool& waits) {
  const ctl::CLive L = a.m->live();
  waits = false;
  if (!L.on) return "";
  if (!a.m->playing()) return "Ready";
  const std::string next = L.songWaits ? L.song : L.wait >= 0 ? L.parts[(size_t)L.wait].name : "";
  if (!next.empty() && L.left >= 0) {
    waits = true;
    const ctl::Model::BarPos p = a.m->barAt(a.m->beat() + 1e-6);
    if (L.left > p.len + .01) return next + " in " + std::to_string((int)std::ceil(L.left / p.len - .01)) + " bars";
    return next + " in " + std::to_string(std::max(1, (int)std::ceil(L.left / p.beat - .01)));
  }
  const int n = barsLeft(a, a.arr->livePlay().partEnd());
  return std::to_string(n) + (n == 1 ? " bar left" : " bars left");
}

void jump(const App& a, double beat) {
  if (onlyShows(a)) return;
  *a.cue = {};
  if (!a.arr->playing()) { a.arr->locate(beat); return; }
  const double b = a.arr->playBeat();
  const ctl::Model::BarPos p = a.m->barAt(b);
  *a.cue = {beat, p.start + p.len, b};
}

void stepCue(const App& a) {
  Cue& c = *a.cue;
  if (!c.on()) return;
  if (!a.arr->playing() || onlyShows(a)) { c = {}; return; }
  const double b = a.arr->playBeat();
  double late = b - c.at;
  if (b < c.from - 1e-3) {  // it went back: round the loop, whose end was that bar line, or somebody moved the playhead
    bool on = false;
    double la = 0, lb = 0;
    if (!a.arr->loopNow(on, la, lb) || !on || b < la || b > la + 1 || lb > c.at + 1e-3) { c = {}; return; }
    late = b - la;
  } else if (b > c.from + 2) { c = {}; return; }  // moved on by hand
  c.from = b;
  if (late < 0) return;
  const double to = c.to + std::min(late, 1.0);  // the frame comes a little after the bar line: the beat goes on without a step
  c = {};
  a.arr->locate(to);
}

}  // namespace fn::tbar
