// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: more of the repeated clip (one clip pulled out; openRepeats, layRepeats and resizeRepeats are in edit.cpp). Where
// its ends close with a whole repeat, its first seam pulled (one repeat longer or shorter, the clip stays), where its notes end,
// and cuts: what lies before and after one stays a repeated clip, in step with the whole (Ilja, 27 Dec 2026).
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "edits.h"
#include "scene.h"
#include "song/arrange_time.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;

namespace {
double num(const Value& v, double d = 0) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
Value N(double v) { return Value::num(std::round(v * 1e6) / 1e6); }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
Value without(const Value& o, const char* k) { return o.find(k) ? fm::objWithout(o, fm::key(k)) : o; }
double startOf(const Value& c) { return num(c.get("start")); }
double lenOf(const Value& c) { return num(c.get("len"), 4); }
bool isMidi(const Value& c) { return c.get("notes").isArr(); }
}  // namespace

double Song::Repeats::unit() const { return p + std::floor((a - p) / l + 1e-6) * l; }

double Song::Repeats::wholeEnd(double t, bool left) const {
  double k = std::round((t - p) / l);
  // at least the piece of one repeat is left, and it ends where the clip beside it begins
  if (left) k = std::min(k, std::ceil((b - p) / l - 1e-6) - 1); else k = std::max(k, std::floor((a - p) / l + 1e-6) + 1);
  if (left && p + k * l < lo - 1e-6) k = std::ceil((lo - p) / l - 1e-6);
  if (!left && p + k * l > hi + 1e-6) k = std::floor((hi - p) / l + 1e-6);
  const double at = p + k * l;
  return (left ? at < b - 1e-6 : at > a + 1e-6) ? at : NAN;
}

bool Song::seamRepeats(const Repeats& from, Repeats& r, double len, bool live) {
  len = std::max(1 / 16.0, len);
  const double p = from.unit();
  if (const Value& c = from.tmpl; !isMidi(c)) {  // audio does not end after its recording
    double full = num(c.get("dur")) * bpm / 60;
    if (!clipRunsFree(c)) if (const std::vector<WarpPt> w = warpPts(c.get("warp")); w.size() > 1) full = w.back().b;
    if (full > 0) len = std::min(len, clipRunsFree(c) && tempo.on() ? tempo.unline(tempo.line(p) + full - from.o) - p : full - from.o);
    if (len < 1 / 16.0) return false;
  }
  r.l = len;
  r.o = from.o;
  r.p = p;
  r.tmpl = from.tmpl;
  return layRepeats(r, from.a, from.b, live, "Length of repeats");
}

std::pair<double, double> Song::notesSpan(const Clip& c) const {
  if (!c.midi || c.noteB <= c.noteA) return {0, 0};
  const double bar = std::max(0.25, barBeats(c.start));
  return {std::min(0.0, std::floor(c.noteA / bar + 1e-3) * bar), std::ceil(c.noteB / bar - 1e-3) * bar};
}

// ---- cuts

void cutRepeatBy(const Value& c, double loc, Value& a, Value& b, const TempoMap& tempo) {
  cutClipBy(c, loc, a, b, tempo);
  if (!c.find("rg")) return;
  // as layRepeats writes a repeat that is cut: its envelopes stay whole, so an end that is pulled out again finds them
  const Value moved = clipEnvMoved(c, [loc](double x) { return x - loc; });
  for (const char* k : {"env", "envL"})
    if (c.find(k)) { a = with(a, k, c.get(k)); b = with(b, k, moved.get(k)); }
  for (const char* k : {"rg", "rgL", "rgO"})
    if (c.find(k)) { a = with(a, k, c.get(k)); b = with(b, k, c.get(k)); }
}

void settleChains(std::vector<Value>& clips, const std::set<std::string>& rgs, const TempoMap& tempo, double at) {
  for (const std::string& rg : rgs) {
    std::vector<Value*> v;
    if (!rg.empty()) for (Value& c : clips) if (text(c.get("rg")) == rg) v.push_back(&c);
    if (v.empty()) continue;
    std::stable_sort(v.begin(), v.end(), [](const Value* x, const Value* y) { return startOf(*x) < startOf(*y); });
    // one repeat's length and where in the content it begins; songs from before rgO: a whole repeat has it
    double l = 0, o = 0;
    bool known = false;
    for (const Value* c : v) l = std::max(l, num(c->get("rgL")));
    if (l <= 0) for (const Value* c : v) l = std::max(l, lenOf(*c));
    for (const Value* c : v) if (!known && c->get("rgO").isNum()) { o = num(c->get("rgO")); known = true; }
    for (const Value* c : v) if (!known && std::fabs(lenOf(*c) - l) < 1e-6) { o = num(c->get("off")); known = true; }
    if (!known) for (const Value* c : v) o = c == v[0] ? num(c->get("off")) : std::min(o, num(c->get("off")));
    auto into = [&](const Value& c) {  // how far into its repeat it begins
      const double d = num(c.get("off")) - o, s = startOf(c);
      return tempo.on() && clipRunsFree(c) ? s - tempo.unline(tempo.line(s) - d) : d;
    };
    auto goesOn = [&](const Value& x, const Value& y) {
      const double seam = startOf(x) + lenOf(x);
      return std::fabs(seam - startOf(y)) < 1e-4 && std::fabs(into(x) + lenOf(x) - l) < 1e-3 && std::fabs(into(y)) < 1e-3 && std::fabs(seam - at) > 0.0101;
    };
    for (size_t i = 0, z; i < v.size(); i = z) {
      for (z = i + 1; z < v.size() && goesOn(*v[z - 1], *v[z]);) ++z;
      const std::string id = i ? "rg" + fm::edits::newId() : rg;
      for (size_t q = i; q < z; ++q)
        *v[q] = z - i < 2 ? without(without(without(*v[q], "rg"), "rgL"), "rgO") : with(with(with(*v[q], "rg", Value::str(id)), "rgL", N(l)), "rgO", N(o));
    }
  }
}

}  // namespace fn::song
