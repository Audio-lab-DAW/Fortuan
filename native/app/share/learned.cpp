// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: adding up what is played, and saying it (see learned.h). No window, no network.
#include "share/learned.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "fn_version.h"

namespace fn::share {
namespace {
constexpr int kMost = 1000000, kLateMost = 200;  // the server refuses more
constexpr double kLen[kLengths - 1] = {.06, .12, .25, .5, 1, 2, 4};

template <size_t N>
frame::Json arr(const std::array<int, N>& a) {
  frame::Json j = frame::Json::array();
  for (int v : a) j.push(frame::Json((double)v));
  return j;
}
template <size_t N>
void readArr(const frame::Json& j, const char* key, std::array<int, N>& a) {
  const frame::Json* v = j.find(key);
  if (!v || v->type != frame::Json::Arr || v->a.size() != N) return;
  for (size_t i = 0; i < N; ++i) a[i] = (int)std::clamp(v->a[i].num(), -1e8, 1e8);
}
template <size_t N>
std::string row(const std::array<int, N>& a) {
  std::string s;
  for (int v : a) s += (s.empty() ? "" : " ") + std::to_string(v);
  return s;
}
}  // namespace

frame::Json Learned::json() const {
  frame::Json j = frame::Json::object();
  j.set("notes", frame::Json((double)notes));
  j.set("step", arr(step));
  j.set("late", arr(late));
  j.set("loud", arr(loud));
  j.set("len", arr(len));
  j.set("move", arr(move));
  return j;
}

Learned Learned::read(const frame::Json& j) {
  Learned l;
  const frame::Json* n = j.find("notes");
  if (!n) return l;
  l.notes = (int)std::clamp(n->num(), 0.0, (double)kMost);
  readArr(j, "step", l.step);
  readArr(j, "late", l.late);
  readArr(j, "loud", l.loud);
  readArr(j, "len", l.len);
  readArr(j, "move", l.move);
  return l;
}

void Listener::note(const std::string& track, int pitch, float vel, bool on, double beat, double bpm, double t) {
  if (!on) {
    const auto it = fDown.find({track, pitch});
    if (it == fDown.end()) return;
    const double d = t - it->second;
    fDown.erase(it);
    int i = 0;
    while (i < kLengths - 1 && d >= kLen[i]) ++i;
    if (learned.len[i] < kMost) ++learned.len[i];
    return;
  }
  if (learned.notes >= kMost / 10) return;  // full: a tenth of the server's limit keeps every sum inside it
  ++learned.notes;
  fDown[{track, pitch}] = t;
  if (std::isfinite(beat) && beat >= 0 && bpm >= 20) {
    const double g = beat * 4, nearest = std::round(g);
    const int i = (int)std::fmod(nearest, kSteps);
    ++learned.step[i];
    learned.late[i] += (int)std::clamp(std::lround((g - nearest) / 4 * 60000 / bpm), (long)-kLateMost, (long)kLateMost);
    learned.loud[i] += (int)std::clamp(std::lround(vel * 127), 0L, 127L);
  }
  const auto last = fLast.find(track);
  // notes struck together are a chord, not a step; after two seconds it is a new start
  if (last != fLast.end() && t - last->second.second > .03 && t - last->second.second < 2) ++learned.move[std::clamp(pitch - last->second.first, -12, 12) + 12];
  fLast[track] = {pitch, t};
}

std::string inWords(const Learned& l) {
  if (!l.notes) return "Nothing yet. Play something.";
  std::string s = std::to_string(l.notes) + (l.notes == 1 ? " note played" : " notes played");
  int timed = 0;
  long long late = 0;
  for (int i = 0; i < kSteps; ++i) timed += l.step[i], late += l.late[i];
  char b[96];
  if (timed) {
    const int ms = (int)std::lround((double)late / timed);
    if (std::abs(ms) < 3) s += "\nTiming: right on the beat";
    else std::snprintf(b, sizeof b, "\nTiming: about %d ms %s the beat", std::abs(ms), ms > 0 ? "behind" : "ahead of"), s += b;
    const int hard = (int)(std::max_element(l.step.begin(), l.step.end()) - l.step.begin());
    std::snprintf(b, sizeof b, "\nMost notes on beat %d%s", hard / 4 + 1, hard % 4 == 0 ? "" : hard % 4 == 2 ? " and a half" : hard % 4 == 1 ? " and a quarter" : " and three quarters");
    s += b;
  }
  if (const auto m = std::max_element(l.len.begin(), l.len.end()); *m) {
    static const char* const kSay[kLengths] = {"very short", "short", "short", "medium", "medium", "long", "long", "very long"};
    s += std::string("\nNotes mostly ") + kSay[m - l.len.begin()];
  }
  if (const auto m = std::max_element(l.move.begin(), l.move.end()); *m) {
    const int d = (int)(m - l.move.begin()) - 12;
    if (!d) s += "\nMost often the same note again";
    else std::snprintf(b, sizeof b, "\nMost often %d semitone%s %s to the next note", std::abs(d), std::abs(d) == 1 ? "" : "s", d > 0 ? "up" : "down"), s += b;
  }
  return s;
}

std::string asSent(const Learned& l) {
  return "Version " FN_DAW_VERSION ", " FN_APP_PLATFORM "\n"
         "Notes: " + std::to_string(l.notes) + "\n"
         "On each 16th of a bar\n  How many: " + row(l.step) + "\n  ms behind, added up: " + row(l.late) + "\n  How hard, added up: " + row(l.loud) + "\n"
         "Lengths, shortest first: " + row(l.len) + "\n"
         "Steps to next note, 12 down to 12 up: " + row(l.move);
}

std::string bodyOf(const Learned& l) {
  frame::Json j = l.json();
  j.set("v", frame::Json(1.0));
  j.set("ver", frame::Json(std::string(FN_DAW_VERSION)));
  j.set("plat", frame::Json(std::string(FN_APP_PLATFORM)));
  return j.dump();
}

}  // namespace fn::share
