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
bool within(const std::vector<Spot>& v, SkSize w, float margin) {
  return std::all_of(v.begin(), v.end(), [&](const Spot& s) {
    return s.r.left() >= margin && s.r.top() >= margin && s.r.right() <= w.width() - margin && s.r.bottom() <= w.height() - margin;
  });
}
SkRect around(const std::vector<Spot>& v) {
  SkRect b = SkRect::MakeEmpty();
  for (const Spot& s : v) b.join(s.r);
  return b;
}
// so far must something go that it is between lo and hi; too big for that: to the middle
float push(float a, float b, float lo, float hi) {
  if (b - a > hi - lo) return (lo + hi - a - b) / 2;
  return a < lo ? lo - a : b > hi ? hi - b : 0;
}

// the slots of one ring. n slots over `span` degrees around the direction `mid`; a whole circle begins at the left
void ring(std::vector<Spot>& out, const std::vector<SkSize>& sizes, size_t from, size_t n, int which, SkPoint c, float r, float turn, float span, float k) {
  const bool whole = span >= 360;
  const float step = whole ? 360.f / (float)n : n > 1 ? span / (float)(n - 1) : 0;
  const float half = whole || n > 1 ? step / 2 : span / 2;
  for (size_t i = 0; i < n; ++i) {
    Spot s;
    s.a = turned(whole ? -90 + step * (float)i : n > 1 ? turn - span / 2 + step * (float)i : turn);
    s.a0 = s.a - half;
    s.a1 = s.a + half;
    s.ring = which;
    const SkSize z = sizes[from + i];
    s.r = boxAt(along(c, s.a, r), {z.width() * k, z.height() * k});
    out.push_back(s);
  }
}

bool rounds(Layout& L, const std::vector<SkSize>& sizes, SkSize window, float k, const Metrics& m) {
  const size_t n = sizes.size(), first = std::min(n, (size_t)shapeInfo(L.shape).first), rest = n - first;
  float deep = 0;
  for (const SkSize& s : sizes) deep = std::max({deep, s.width(), s.height()});
  L.rings = true;
  L.open = L.shape == Shape::Half || L.shape == Shape::Fan;
  L.thick = deep * k;
  const float least = (L.shape == Shape::Fan ? m.fan : m.radius) * k, gap = m.gap * k;
  float step = L.thick + gap;  // from ring to ring
  auto build = [&](float r, float turn, float span) {
    L.spots.clear();
    L.radius[0] = r;
    L.radius[1] = rest ? r + step : 0;
    L.turn = turn;
    L.span = span;
    ring(L.spots, sizes, 0, first, 0, L.mid, r, turn, span, k);
    if (rest) ring(L.spots, sizes, first, rest, 1, L.mid, L.radius[1], turn, span, k);
  };
  L.mid = L.at;
  if (rest)  // boxes that stand behind each other on a diagonal need more than their height
    for (const float most = step * 1.45f; step < most; step += 2 * k) {
      build(least * 3, 0, L.open ? 180.f : 360.f);
      const std::vector<Spot> all = L.spots;
      bool clear = true;
      for (size_t i = 0; i < first && clear; ++i)
        for (size_t j = first; j < n && clear; ++j) clear = apart({all[i], all[j]}, gap);
      if (clear) break;
    }
  if (!L.open) {
    float r = least;
    do { build(r, 0, 360); r += 4 * k; } while (!apart(L.spots, gap) && r < 1200);
    const SkRect b = around(L.spots);
    L.mid = L.at + SkPoint{push(b.left(), b.right(), m.margin, window.width() - m.margin), push(b.top(), b.bottom(), m.margin, window.height() - m.margin)};
    build(L.radius[0], 0, 360);
    return within(L.spots, window, m.margin - 0.5f);
  }
  const float full = L.shape == Shape::Half ? 180.f : std::min(120.f, 30.f * (float)std::max<size_t>(1, first - 1));
  // where there is room: straight up and whole, as wide as its words need
  for (float r = least; r < least + 380 * k; r += 4 * k) {
    build(r, 0, full);
    if (!within(L.spots, window, m.margin)) break;
    if (apart(L.spots, gap)) return true;
  }
  for (const float wide : {step, (L.thick + gap) * 1.45f}) {
    step = wide;
    for (float r = least; r < least + 380 * k; r += 6 * k)
      for (float part : {1.f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f})
        for (float turn : {0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f}) {
          build(r, turn, full * part);
          if (within(L.spots, window, m.margin) && apart(L.spots, gap)) return true;
        }
    if (!rest) break;
  }
  build(least, 0, full);
  return false;
}

void cells(Layout& L, const std::vector<SkSize>& sizes, SkSize window, float k, const Metrics& m) {
  const int n = (int)sizes.size(), first = shapeInfo(L.shape).first;
  SkSize z{0, 0};
  for (const SkSize& s : sizes) z = {std::max(z.width(), s.width() * k), std::max(z.height(), s.height() * k)};
  const float gap = m.gap * k;
  if (L.shape == Shape::Honey) {  // the pointer's place in the middle, 6 around it, 12 around these ... from the left, clockwise
    const float w = std::max(z.width(), z.height() * 1.06f) + gap, h = std::max(z.height() + gap, w * 0.866f);
    // one ring's corners: left, up left, up right, right, down right, down left
    const SkPoint corner[6] = {{-w, 0}, {-w / 2, -h}, {w / 2, -h}, {w, 0}, {w / 2, h}, {-w / 2, h}};
    for (int left = n, q = 1; left > 0; ++q)
      for (int side = 0; side < 6 && left > 0; ++side)
        for (int i = 0; i < q && left > 0; ++i, --left) {
          const SkPoint a = corner[side], b = corner[(side + 1) % 6];
          const SkPoint p{a.x() * (float)(q - i) + b.x() * (float)i, a.y() * (float)(q - i) + b.y() * (float)i};
          Spot s;
          s.ring = q - 1;
          s.r = boxAt(L.at + p, z);
          L.spots.push_back(s);
        }
  } else {
    int cols = 1, rows = 1;
    if (L.shape == Shape::Grid) cols = n <= 1 ? 1 : n <= 4 ? 2 : n <= 9 ? 3 : n <= 20 ? 4 : 6;
    if (L.shape == Shape::Row) cols = std::min(n, first);
    if (L.shape == Shape::Column) cols = (n + first - 1) / first;
    rows = (n + cols - 1) / cols;
    if (L.shape == Shape::Column) rows = std::min(n, first);
    const SkPoint a = L.at - SkPoint{((z.width() + gap) * (float)cols - gap) / 2, ((z.height() + gap) * (float)rows - gap) / 2};
    for (int i = 0; i < n; ++i) {
      const int col = L.shape == Shape::Column ? i / rows : i % cols, row = L.shape == Shape::Column ? i % rows : i / cols;
      Spot s;
      s.r = SkRect::MakeXYWH(a.x() + (float)col * (z.width() + gap), a.y() + (float)row * (z.height() + gap), z.width(), z.height());
      L.spots.push_back(s);
    }
  }
  const SkRect b = around(L.spots);
  const SkPoint d{push(b.left(), b.right(), m.margin, window.width() - m.margin), push(b.top(), b.bottom(), m.margin, window.height() - m.margin)};
  for (Spot& s : L.spots) s.r.offset(d);
  L.mid = L.at + d;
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
    L.reach = m.reach;
    if (sizes.empty()) return L;
    if (s == Shape::Half || s == Shape::Fan || s == Shape::Circle || s == Shape::Rings) {
      if (rounds(L, sizes, window, L.scale, m)) break;
    } else {
      cells(L, sizes, window, L.scale, m);
      if (within(L.spots, window, m.margin - 0.5f)) break;
    }
  }
  return L;
}

SkRect Layout::bounds() const { return around(spots); }
bool Layout::inside(SkSize w, float margin) const { return within(spots, w, margin); }

int Layout::near_(SkPoint p) const {
  int best = -1;
  if (rings) {
    const float d = SkPoint::Distance(p, mid);
    if (d <= dead) return -1;
    const float a = bearing(mid, p);
    if (open && std::fabs(turned(a - turn)) > span / 2 + std::min(22.f, spots.size() > 1 ? (spots[0].a1 - spots[0].a0) / 2 : 90.f)) return -1;
    const int ring = radius[1] > 0 && d > (radius[0] + radius[1]) / 2 ? 1 : 0;
    float off = 1e9f;
    for (int i = 0; i < (int)spots.size(); ++i)
      if (spots[(size_t)i].ring == ring)
        if (const float o = std::fabs(turned(a - spots[(size_t)i].a)); o < off) off = o, best = i;
    return best;
  }
  float least = 1e18f;
  for (int i = 0; i < (int)spots.size(); ++i) {
    const SkRect& r = spots[(size_t)i].r;
    const float x = (p.x() - r.centerX()) / std::max(1.f, r.width()), y = (p.y() - r.centerY()) / std::max(1.f, r.height());
    if (const float d = x * x + y * y; d < least) least = d, best = i;
  }
  if (best < 0) return -1;
  if (shape == Shape::Honey && SkPoint::Distance(p, mid) < SkPoint::Distance(p, spots[(size_t)best].c())) return -1;  // the free place in the middle
  const SkRect b = bounds().makeOutset(reach, reach);
  return b.contains(p.x(), p.y()) ? best : -1;
}

int Layout::hit(SkPoint p, bool hold) const {
  if (hold && still(p)) return -1;
  for (int i = 0; i < (int)spots.size(); ++i) if (spots[(size_t)i].r.contains(p.x(), p.y())) return i;
  if (rings && still(p)) return -1;
  return near_(p);
}

int Layout::flick(SkPoint p) const {
  const SkPoint q = p + (mid - at);  // the shape moved in from an edge: nobody has seen that, so the hand's own direction counts
  for (int i = 0; i < (int)spots.size(); ++i) if (spots[(size_t)i].r.contains(q.x(), q.y())) return i;
  return near_(q);
}

}  // namespace fn::picker
