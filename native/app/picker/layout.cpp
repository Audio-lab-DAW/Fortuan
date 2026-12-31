// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "picker/layout.h"

#include <algorithm>
#include <cmath>

namespace fn::picker {
namespace {
constexpr float kDeg = 57.29577951f;

SkRect boxAt(SkPoint c, SkSize s) { return SkRect::MakeXYWH(c.x() - s.width() / 2, c.y() - s.height() / 2, s.width(), s.height()); }

bool apart(const std::vector<Spot>& v, float gap) {
  for (size_t i = 0; i < v.size(); ++i)
    for (size_t j = i + 1; j < v.size(); ++j) {
      const SkRect &a = v[i].r, &b = v[j].r;
      const float dx = std::max(b.left() - a.right(), a.left() - b.right()), dy = std::max(b.top() - a.bottom(), a.top() - b.bottom());
      if (std::max(dx, dy) < gap - 0.01f) return false;
    }
  return true;
}
// so far must something go that it is between lo and hi; too big for that: to the middle
float push(float a, float b, float lo, float hi) {
  if (b - a > hi - lo) return (lo + hi - a - b) / 2;
  return a < lo ? lo - a : b > hi ? hi - b : 0;
}
// all of it into the window; the hand's own middle stays (Layout::at)
void shift(Layout& L, SkSize window, float margin) {
  const SkRect b = L.bounds();
  const SkPoint d{push(b.left(), b.right(), margin, window.width() - margin), push(b.top(), b.bottom(), margin, window.height() - margin)};
  for (Spot& s : L.spots) s.r.offset(d);
  L.mid += d;
}

// The slots of one ring around L.mid, as narrow as they can stand. Returns where it ends
float ring(Layout& L, const std::vector<SkSize>& sizes, const std::vector<size_t>& ids, int which, float span, float start, float least, float k, const Metrics& m) {
  const size_t n = ids.size();
  if (!n) return 0;
  const bool compass = L.shape == Shape::Compass && which == 0;
  const float step = span / (float)n, gap = (L.wedges ? m.cut : m.gap) * k;
  std::vector<Spot> own(n);
  std::vector<SkSize> z(n);
  float deep = 0;
  for (size_t i = 0; i < n; ++i) {
    Spot& s = own[i];
    s.ring = which;
    s.a = span < 360 ? -span / 2 + step * ((float)i + 0.5f) : ((float)i - std::round((float)n / 4)) * step;
    float half = step / 2;
    if (compass) { s.a = ((float)i - 2) * 45; half = i % 2 ? 15.f : 30.f; }  // the straight ways are the ones a hand hits best
    s.a = turned(s.a + (span < 360 ? L.turn : 0));
    s.a0 = s.a - half;
    s.a1 = s.a + half;
    z[i] = {sizes[ids[i]].width() * k, sizes[ids[i]].height() * k};
    deep = std::max(deep, std::fabs(std::sin(s.a / kDeg)) * z[i].width() / 2 + std::fabs(std::cos(s.a / kDeg)) * z[i].height() / 2);
  }
  deep += m.rim * k;
  float r = std::max(start * k, least + deep);
  for (; r < 1400; r += 2) {
    for (size_t i = 0; i < n; ++i) own[i].r = boxAt(along(L.mid, own[i].a, r), z[i]);
    bool ok = apart(own, gap);
    for (const Spot& o : L.spots) for (const Spot& s : own) ok = ok && apart({o, s}, gap);
    if (L.wedges && n > 1)
      for (const Spot& s : own)
        for (int c = 0; c < 4 && ok; ++c) {
          const SkPoint p{c & 1 ? s.r.right() - 1 : s.r.left() + 1, c & 2 ? s.r.bottom() - 1 : s.r.top() + 1};
          ok = std::fabs(turned(bearing(L.mid, p) - s.a)) <= (s.a1 - s.a0) / 2;
        }
    if (ok) break;
  }
  for (Spot& s : own) { s.r0 = r - deep; s.r1 = r + deep; L.spots.push_back(s); }
  return r + deep;
}

void arcs(Layout& L, const std::vector<SkSize>& sizes, float part, float k, const Metrics& m) {
  const size_t n = sizes.size(), first = std::min(n, (size_t)shapeInfo(L.shape).first);
  std::vector<size_t> a, b;
  for (size_t i = 0; i < n; ++i) (i < first ? a : b).push_back(i);
  L.spots.clear();
  const float start = L.shape == Shape::Half ? m.half : L.shape == Shape::Fan ? m.fan : L.shape == Shape::Rings ? m.rings : L.shape == Shape::Compass ? m.compass : m.circle;
  const float span = L.shape == Shape::Half ? m.halfSpan : L.shape == Shape::Fan ? m.fanSpan : 360, span2 = L.shape == Shape::Fan ? m.fanSpan2 : span;
  const float end = ring(L, sizes, a, 0, L.open ? span * part : 360, start, m.dead + 8, k, m);
  L.split = b.empty() ? 0 : end + 1;
  ring(L, sizes, b, 1, L.open ? span2 * part : 360, 0, end + 1.5f * k, k, m);
}

bool rounds(Layout& L, const std::vector<SkSize>& sizes, SkSize window, float k, const Metrics& m) {
  L.rings = true;
  L.open = L.shape == Shape::Half || L.shape == Shape::Fan;
  if (!L.open) {
    arcs(L, sizes, 1, k, m);
    shift(L, window, m.margin);
    return L.inside(window, m.margin - 0.5f);
  }
  for (const float part : {1.f, 0.85f, 0.7f, 0.55f, 0.4f, 0.3f})
    for (int t = 0; t <= 180; t += 15)
      for (const int turn : {t, -t}) {
        L.turn = (float)turn;
        arcs(L, sizes, part, k, m);
        if (L.inside(window, m.margin - 0.5f)) return true;
        if (t == 0 || t == 180) break;
      }
  L.turn = 0;
  arcs(L, sizes, 1, k, m);
  return false;
}

void cells(Layout& L, const std::vector<SkSize>& sizes, SkSize window, float k, const Metrics& m) {
  const int n = (int)sizes.size(), first = shapeInfo(L.shape).first;
  float w = 0, h = 0;
  for (const SkSize& s : sizes) { w = std::max(w, s.width() * k); h = std::max(h, s.height() * k); }
  const float gap = (m.joined ? m.cut : m.gap) * k, dx = w + gap, dy = h + gap, free_ = std::max(m.hole * k, 2 * m.dead + 4);
  auto put = [&](float x, float y) {
    Spot s;
    s.r = boxAt(L.mid + SkPoint{x, y}, {w, h});
    L.spots.push_back(s);
  };
  // on both sides of the free place: number i of `a` before it, the others behind it
  auto beside = [&](int i, int a, float size, float step) { return i < a ? -(free_ / 2 + size / 2 + (float)(a - 1 - i) * step) : free_ / 2 + size / 2 + (float)(i - a) * step; };
  if (L.shape == Shape::Honey) {  // the pointer's place in the middle, 6 around it, 12 around these ... clockwise
    L.hex = w / 2 + 3;
    while (L.hex * 0.866f < h / 2 + 2 || L.hex - h / 3.464f < w / 2 + 1) L.hex += 1;
    const float d = 2 * L.hex * 0.866f + (m.joined ? 1.5f : m.gap) * k;
    for (int left = n, q = 1; left > 0; ++q)
      for (int side = 0; side < 6 && left > 0; ++side)
        for (int i = 0; i < q && left > 0; ++i, --left) {
          const SkPoint a = along({0, 0}, -120.f + 60.f * (float)side, d * (float)(q - i)), b = along({0, 0}, -60.f + 60.f * (float)side, d * (float)i);
          put(a.x() + b.x(), a.y() + b.y());
        }
  } else if (L.shape == Shape::Grid && n <= 8) {  // three by three around the pointer
    const float px = std::max(dx, m.dead + 3 + w / 2), py = std::max(dy, m.dead + 3 + h / 2);
    for (int i = 0; i < n; ++i) { const int q = i < 4 ? i : i + 1; put((float)(q % 3 - 1) * px, (float)(q / 3 - 1) * py); }
  } else if (L.shape == Shape::Grid) {
    const int cols = n <= 16 ? 4 : 6, rows = (n + cols - 1) / cols;
    for (int i = 0; i < n; ++i) put(beside(i % cols, cols / 2, w, dx), ((float)(i / cols) - (float)(rows - 1) / 2) * dy);
  } else {  // a column, a row; more than one holds go beside it
    const int lines = (n + first - 1) / first, most = std::min(n, first), a = (most + 1) / 2;
    for (int i = 0; i < n; ++i) {
      const float over = (float)(i / first) - (float)(lines - 1) / 2;
      if (L.shape == Shape::Column) put(over * dx, beside(i % first, a, h, dy)); else put(beside(i % first, a, w, dx), over * dy);
    }
  }
  shift(L, window, m.margin);
}
}  // namespace

float turned(float a) {
  while (a > 180) a -= 360;
  while (a <= -180) a += 360;
  return a;
}
float bearing(SkPoint from, SkPoint to) { return std::atan2(to.x() - from.x(), from.y() - to.y()) * kDeg; }
SkPoint along(SkPoint from, float a, float dist) { return {from.x() + std::sin(a / kDeg) * dist, from.y() - std::cos(a / kDeg) * dist}; }

Layout layOut(Shape s, const std::vector<SkSize>& sizes, SkPoint at, SkSize window, float k, const Metrics& m) {
  Layout L;
  for (float smaller = 1; smaller > 0.2f; smaller *= 0.9f) {
    L = {};
    L.shape = s;
    L.at = L.mid = at;
    L.scale = k * smaller;
    L.dead = m.dead;
    L.click = m.click;
    if (sizes.empty()) return L;
    const bool rings = s == Shape::Half || s == Shape::Fan || s == Shape::Circle || s == Shape::Rings || s == Shape::Compass;
    L.wedges = m.joined && rings;
    if (rings) {
      if (rounds(L, sizes, window, L.scale, m)) break;
    } else {
      cells(L, sizes, window, L.scale, m);
      if (L.inside(window, m.margin - 0.5f)) break;
    }
  }
  return L;
}

bool Layout::past(int i, SkPoint p) const {
  if (i < 0) return false;
  const Spot& s = spots[(size_t)i];
  if (rings) return !(split > 0 && s.ring == 0) && SkPoint::Distance(p, mid) > s.r1 + 10;  // behind the inner ring is the outer one
  return !bounds().makeOutset(10, 10).contains(p.x(), p.y());
}

SkRect Layout::area(int i) const {
  const Spot& s = spots[(size_t)i];
  if (hex > 0) return boxAt(s.c(), {2 * hex, 1.7321f * hex});
  SkRect b = s.r;
  if (!wedges) return b;
  auto with = [&](float a, float r) { const SkPoint p = along(mid, a, r); b.join(SkRect::MakeXYWH(p.x() - 0.5f, p.y() - 0.5f, 1, 1)); };
  for (const float a : {s.a0, s.a, s.a1}) { with(a, s.r0); with(a, s.r1); }
  for (const float a : {-360.f, -270.f, -180.f, -90.f, 0.f, 90.f, 180.f, 270.f, 360.f}) if (a > s.a0 && a < s.a1) with(a, s.r1);
  return b;
}
SkRect Layout::bounds() const {
  SkRect b = SkRect::MakeEmpty();
  for (int i = 0; i < (int)spots.size(); ++i) b.join(area(i));
  return b;
}
bool Layout::inside(SkSize w, float margin) const {
  const SkRect b = bounds();
  return b.left() >= margin && b.top() >= margin && b.right() <= w.width() - margin && b.bottom() <= w.height() - margin;
}

int Layout::closest(SkPoint p) const {
  const float d = SkPoint::Distance(p, mid);
  if (d <= dead) return -1;
  int best = -1;
  if (rings) {
    const float a = bearing(mid, p);
    auto of = [&](int ring) {
      float least = 1e9f;
      best = -1;
      for (int i = 0; i < (int)spots.size(); ++i) {
        const Spot& s = spots[(size_t)i];
        const float off = std::fabs(turned(a - s.a)), half = (s.a1 - s.a0) / 2;
        if (s.ring == ring && (!open || off <= half + 5) && off / half < least) least = off / half, best = i;
      }
      return best;
    };
    const int ring = split > 0 && d > split ? 1 : 0;
    return of(ring) >= 0 || split <= 0 ? best : of(1 - ring);
  }
  float least = 1e18f;
  for (int i = 0; i < (int)spots.size(); ++i) {
    const SkRect& r = spots[(size_t)i].r;
    const float x = std::max({0.f, r.left() - p.x(), p.x() - r.right()}), y = std::max({0.f, r.top() - p.y(), p.y() - r.bottom()});
    if (const float q = std::hypot(x, y) + SkPoint::Distance(p, spots[(size_t)i].c()) * 0.001f; q < least) least = q, best = i;
  }
  return best;
}

int Layout::hit(SkPoint p, bool hold) const {
  if (hold && still(p)) return -1;
  for (int i = 0; i < (int)spots.size(); ++i) if (spots[(size_t)i].r.contains(p.x(), p.y())) return i;
  if (!hold && !bounds().makeOutset(click, click).contains(p.x(), p.y())) return -1;
  return closest(p);
}

int Layout::flick(SkPoint p) const {
  const SkPoint q = p + (mid - at);  // the shape moved in from an edge: nobody has seen that, so the hand's own direction counts
  for (int i = 0; i < (int)spots.size(); ++i) if (spots[(size_t)i].r.contains(q.x(), q.y())) return i;
  return closest(q);
}

}  // namespace fn::picker
