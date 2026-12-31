// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See device_load.h.
#include "mixer/device_load.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/ui/theme.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace fn::ui {
namespace {
SkPaint solid(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
SkPaint line(SkColor c, float w) { SkPaint p = solid(c); p.setStroke(true); p.setStrokeWidth(w); p.setStrokeCap(SkPaint::kRound_Cap); p.setStrokeJoin(SkPaint::kRound_Join); return p; }
constexpr int kLately = 20;  // ten seconds
}  // namespace

const char* DeviceLoad::word() const {
  switch (state) {
    case Heavy: return "Heavy";
    case Spikes: return "Spikes";
    case Gaps: return "Gaps";
    case Stopped: return "Stopped";
    case Asleep: return "Asleep";
    case Frozen: return "Frozen";
    case Off: return "Off";
    default: return "";
  }
}

std::string DeviceLoad::number() const { return state == Unknown || state == Stopped ? "\u2013" : Impact::text(pct); }

std::string DeviceLoad::sentence() const {
  switch (state) {
    case Idle: return "Nothing plays, so it needs nothing now.";
    case Light: return "Light. Nothing to do.";
    case Heavy: return heat > 1 ? "Heavy all the time. Freezing helps." : "A bit heavy. Fine, unless many are like this.";
    case Spikes: return "It jumps now and then. A bigger buffer helps.";
    case Gaps: return "Sound came too late " + (gaps == 1 ? std::string("once") : std::to_string(gaps) + " times") + ". This device took longest.";
    case Stopped: return "Plug-in stopped working and is silent.";
    case Asleep: return "Asleep. It wakes when sound comes in.";
    case Frozen: return "Frozen. It needs nothing.";
    case Off: return "Off. It needs nothing.";
    default: return "Play song to measure it.";
  }
}

SkColor DeviceLoad::colour(const Theme& t) const {
  if (state == Gaps || state == Stopped || (state == Heavy && heat > 1)) return t.over;
  return state == Heavy || state == Spikes ? t.warn : t.lab;
}

void drawLoadSign(SkCanvas* c, SkPoint m, DeviceLoad::State s, SkColor ink, SkColor ground) {
  const float x = m.x(), y = m.y();
  SkPathBuilder p;
  switch (s) {
    case DeviceLoad::Spikes:  // a quiet line with one high peak
      p.moveTo(x - 5.5f, y + 3).lineTo(x - 2.5f, y + 3).lineTo(x, y - 5).lineTo(x + 2.5f, y + 3).lineTo(x + 5.5f, y + 3);
      c->drawPath(p.detach(), line(ink, 1.4f));
      return;
    case DeviceLoad::Gaps:
    case DeviceLoad::Stopped:  // a warning triangle
      p.moveTo(x, y - 4.6f).lineTo(x + 5.2f, y + 4.2f).lineTo(x - 5.2f, y + 4.2f).close();
      { const SkPath t = p.detach(); c->drawPath(t, solid(ink)); c->drawPath(t, line(ink, 1.6f)); }
      c->drawLine(x, y - 1.8f, x, y + 1, line(ground, 1.4f));
      c->drawCircle(x, y + 3.2f, 0.85f, solid(ground));
      return;
    case DeviceLoad::Asleep: {  // a moon
      c->save();
      c->clipPath(SkPath::Circle(x + 2.8f, y - 1.8f, 4.1f), SkClipOp::kDifference, true);
      c->drawCircle(x, y, 4.8f, solid(ink));
      c->restore();
      return;
    }
    case DeviceLoad::Frozen:
      for (int q = 0; q < 3; ++q) {
        const float a = 1.5707963f + q * 1.0471976f, dx = std::cos(a) * 5, dy = std::sin(a) * 5;
        c->drawLine(x - dx, y - dy, x + dx, y + dy, line(ink, 1.2f));
      }
      return;
    default: break;
  }
  // a chip: its body with two legs on every side; filled when it is heavy
  for (float d : {-1.7f, 1.7f}) {
    c->drawLine(x + d, y - 5.4f, x + d, y - 3.6f, line(ink, 1));
    c->drawLine(x + d, y + 3.6f, x + d, y + 5.4f, line(ink, 1));
    c->drawLine(x - 5.4f, y + d, x - 3.6f, y + d, line(ink, 1));
    c->drawLine(x + 3.6f, y + d, x + 5.4f, y + d, line(ink, 1));
  }
  const SkRect b = SkRect::MakeLTRB(x - 3.4f, y - 3.4f, x + 3.4f, y + 3.4f);
  if (s == DeviceLoad::Heavy) {
    c->drawRRect(SkRRect::MakeRectXY(b.makeOutset(.5f, .5f), 1.2f, 1.2f), solid(ink));
    c->drawLine(x, y - 2, x, y + .5f, line(ground, 1.3f));
    c->drawCircle(x, y + 2.3f, 0.75f, solid(ground));
  } else c->drawRRect(SkRRect::MakeRectXY(b, 1, 1), line(ink, 1.2f));
}

void drawLoadBars(SkCanvas* c, const SkRect& r, const LoadBook::Trace* t, const Theme& th, int last) {
  const float w = r.width() / (float)last;
  // 100 % of a core is as high as the room; small numbers keep some height (a root), so a light device still shows life
  auto high = [&](double v) { return (float)std::sqrt(std::clamp(v / 100, 0.0, 1.0)) * r.height(); };
  for (int i = 0; i < last; ++i) {
    const int k = LoadBook::kSteps - last + i;
    const float x = r.left() + i * w;
    if (!t || LoadBook::kSteps - k > t->n) { c->drawRect(SkRect::MakeXYWH(x, r.bottom() - 1, std::max(1.f, w - 1), 1), solid(withAlpha(th.lab, .35f))); continue; }
    const int heat = Impact::heat(t->pct[k]);
    const SkColor col = t->mark[k] == LoadBook::Gap ? th.over : t->mark[k] == LoadBook::Spike ? th.warn : heat > 1 ? th.over : heat ? th.warn : th.lab;
    c->drawRect(SkRect::MakeLTRB(x, r.bottom() - std::max(1.f, high(t->pct[k])), x + std::max(1.f, w - 1), r.bottom()), solid(withAlpha(col, .9f)));
    if (t->mark[k]) c->drawCircle(x + w / 2, r.top() + 1.5f, 1.5f, solid(col));
  }
}

// ---- the book
int LoadBook::Trace::count(Mark m, int last) const {
  int k = 0;
  for (int i = kSteps - std::min(last, n); i < kSteps; ++i) k += mark[i] == m;
  return k;
}
float LoadBook::Trace::most(int last) const {
  float v = 0;
  for (int i = kSteps - std::min(last, n); i < kSteps; ++i) v = std::max(v, top[i]);
  return v;
}

bool LoadBook::take(const Impact& in, double t, double block) {
  if (in.serial == fSeen) return false;
  fSeen = in.serial;
  fAt = t;
  fIdle = false;
  std::map<std::string, std::map<std::string, Trace>> next;
  Trace* slowest = nullptr;
  for (const auto& [track, l] : in.all()) {
    auto was = fAll.find(track);
    auto put = [&](const std::string& id, double pct, double top) {
      Trace& tr = next[track][id];
      if (was != fAll.end()) if (auto it = was->second.find(id); it != was->second.end()) tr = it->second;
      std::move(tr.pct + 1, tr.pct + kSteps, tr.pct);
      std::move(tr.top + 1, tr.top + kSteps, tr.top);
      std::move(tr.mark + 1, tr.mark + kSteps, tr.mark);
      const int z = kSteps - 1;
      tr.pct[z] = (float)pct;
      tr.top[z] = (float)top;
      // a jump that can be heard: one step took a good part of the time a whole block has, and far more than this device's usual
      const double room = std::max(block, l.step), usual = pct / 100 * l.step;
      tr.mark[z] = room > 0 && top >= 0.3 * room && top >= 4 * usual ? Spike : None;
      tr.n = std::min(kSteps, tr.n + 1);
      tr.frozen = l.frozen;
      if (!slowest || top > slowest->top[z]) slowest = &tr;
    };
    if (l.inst > 0 || l.instTop > 0) put("inst", l.inst, l.instTop);
    else if (was != fAll.end() && was->second.count("inst")) put("inst", 0, 0);
    for (size_t k = 0; k < l.fx.size(); ++k) if (!l.fx[k].first.empty()) put(l.fx[k].first, l.fx[k].second, k < l.fxTop.size() ? l.fxTop[k] : 0);
  }
  // the sound came too late: only the device that took the longest is told so, and only when it took enough to matter
  if (in.late > 0 && slowest) {
    const int z = kSteps - 1;
    if (slowest->pct[z] >= 15 || slowest->top[z] >= 0.3 * block) slowest->mark[z] = Gap;
  }
  fAll = std::move(next);
  return true;
}

const LoadBook::Trace* LoadBook::trace(const std::string& track, const std::string& id) const {
  const auto t = fAll.find(track);
  if (t == fAll.end()) return nullptr;
  const auto d = t->second.find(id);
  return d == t->second.end() ? nullptr : &d->second;
}

DeviceLoad LoadBook::of(const std::string& track, const std::string& id, bool on, bool stopped) const {
  DeviceLoad l;
  const Trace* tr = trace(track, id);
  if (tr) {
    l.pct = tr->now();
    l.top = tr->most(kLately);
    l.gaps = tr->count(Gap);
  }
  if (stopped) { l.state = DeviceLoad::Stopped; return l; }
  if (!on) { l.pct = 0; l.state = DeviceLoad::Off; return l; }
  if (!tr) return l;
  if (idle()) { l.pct = 0; l.state = DeviceLoad::Idle; return l; }
  l.heat = Impact::heat(l.pct);
  const bool rests = tr->pct[kSteps - 1] < 0.02f && tr->top[kSteps - 1] <= 0;
  if (tr->count(Gap, kLately)) l.state = DeviceLoad::Gaps;
  else if (rests) { l.pct = 0; l.state = tr->frozen ? DeviceLoad::Frozen : DeviceLoad::Asleep; }
  else if (l.heat > 1) l.state = DeviceLoad::Heavy;
  else if (tr->count(Spike, kLately) >= 3) l.state = DeviceLoad::Spikes;
  else l.state = l.heat ? DeviceLoad::Heavy : DeviceLoad::Light;
  return l;
}

std::vector<LoadBook::Row> LoadBook::heaviest(size_t most) const {
  std::vector<Row> v;
  for (auto& [track, m] : fAll) for (auto& [id, tr] : m) if (tr.now() >= 0.05f) v.push_back({track, id, tr.now()});
  std::stable_sort(v.begin(), v.end(), [](const Row& a, const Row& b) { return a.pct > b.pct; });
  if (v.size() > most) v.resize(most);
  return v;
}

void LoadBook::changed(const std::string& track, const std::string& id, double t) {
  const auto a = fAll.find(track);
  if (a == fAll.end()) return;
  const auto d = a->second.find(id);
  if (d == a->second.end()) return;
  Trace& tr = d->second;
  if (tr.base < 0 || t - tr.baseAt > 2) tr.base = tr.now();  // one long turn of a knob is one change
  tr.baseAt = t;
}

bool LoadBook::since(const std::string& track, const std::string& id, double t, double* pct) const {
  const Trace* tr = trace(track, id);
  if (!tr || tr->base < 0 || t - tr->baseAt < 1.5 || idle()) return false;  // (the reading is calmed: it needs a moment)
  *pct = tr->now() - tr->base;
  return true;
}

}  // namespace fn::ui
