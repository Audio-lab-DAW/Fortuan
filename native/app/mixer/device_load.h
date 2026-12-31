// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how heavy one device is (Ilja, 29 Dec 2026: "for every VST and for every device ... an indicator how much CPU it
// takes, with a warning if it's giving problems"; docs/native-ui/devices.md, "The CPU of every device"). The Mixer's reading
// (impact.h) already holds each device's time; the book keeps its last 30 seconds and says in one word what is wrong. It adds no
// measuring, no timer and no thread: it takes a reading when the Mixer's Impact has a new one, and only while a device is in sight.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/ui/view.h"
#include "mixer/impact.h"

namespace fn::ui {

struct DeviceLoad {
  enum State { Unknown, Idle, Light, Heavy, Spikes, Gaps, Stopped, Asleep, Frozen, Off };
  State state = Unknown;
  double pct = 0;   // of one processor core, as in the Mixer
  int heat = 0;     // Impact::heat
  int gaps = 0;     // how often in the last 30 s the sound came too late while this one took the longest
  double top = 0;   // the longest it took in the last ten seconds, ms
  const char* word() const;       // "Heavy", "Spikes", "Gaps", "Asleep" ...; "" = nothing to say
  std::string number() const;     // "12%"
  std::string sentence() const;   // what it means and what helps
  bool warns() const { return state == Heavy || state == Spikes || state == Gaps || state == Stopped; }
  SkColor colour(const Theme& t) const;
  bool looks(const DeviceLoad& o) const { return state == o.state && heat == o.heat && number() == o.number(); }  // the same on screen
};
void drawLoadSign(SkCanvas* c, SkPoint mid, DeviceLoad::State s, SkColor ink, SkColor ground);  // 12 points: a chip, a spike, a triangle, a moon, a snowflake

class LoadBook {
 public:
  static constexpr int kSteps = 60;  // two a second: 30 s
  enum Mark : uint8_t { None, Spike, Gap };
  struct Trace {
    float pct[kSteps] = {}, top[kSteps] = {};
    uint8_t mark[kSteps] = {};
    int n = 0;                       // how many of them are filled, the newest last
    bool frozen = false;
    double base = -1, baseAt = -1;   // what it needed before the last change of a setting, and when that was
    float now() const { return n ? pct[kSteps - 1] : 0; }
    int count(Mark m, int last = kSteps) const;
    float most(int last = kSteps) const;
  };
  struct Row { std::string track, id; double pct = 0; };
  // takes the reading when there is a new one (the caller has asked impact.step); block = the sound card's block in ms. true = news
  bool take(const Impact& now, double t, double block);
  void clear() { fAll.clear(); fSeen = -1; }
  // id: the effect's, or "inst". on = it is switched on; stopped = its process is gone
  DeviceLoad of(const std::string& track, const std::string& id, bool on, bool stopped) const;
  const Trace* trace(const std::string& track, const std::string& id) const;
  std::vector<Row> heaviest(size_t most) const;
  void changed(const std::string& track, const std::string& id, double t);  // the hand turned something in it
  bool since(const std::string& track, const std::string& id, double t, double* pct) const;  // how much more it needs since then
  // the engine was asked and had nothing new for a while: nothing is worked out, the song stands still. true = that is news
  bool settle(double t, double after) { if (fIdle || fAt < 0 || t - fAt < after) return false; return fIdle = true; }
  bool idle() const { return fIdle; }

 private:
  std::map<std::string, std::map<std::string, Trace>> fAll;
  int fSeen = -1;
  double fAt = -1;
  bool fIdle = false;
};
void drawLoadBars(SkCanvas* c, const SkRect& r, const LoadBook::Trace* t, const Theme& th, int last);  // its last readings as thin bars

}  // namespace fn::ui
