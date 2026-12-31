// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/ui/sharp_hand.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

#include "core/ui/anim.h"
#include "core/ui/sharp.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"

namespace fn::ui {
namespace {
constexpr float kRad = 3.14159265f / 180;
// one eighth of the round, the rest is its mirror: chosen by measuring every half degree at five sizes, no gap over 5.5 degrees
constexpr float kPlaces[] = {0, 5.194f, 10, 14.036f, 19.5f, 23.199f, 26.5f, 30.5f, 36.027f, 39.806f, 45};

float toLight(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float toScreen(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

struct Mask {
  int n = 0;  // n x n pixels
  std::vector<float> a;
};
struct Shape { float ca, sa, mid, half, w; int w0, reach; };  // the hub is the middle of a pixel for an odd width, an edge for an even one

// how much of each pixel the hand covers
void cover(const Shape& h, float shift, float wide, float longer, int ss, Mask& m) {
  const bool odd = h.w0 % 2;
  m.n = 2 * h.reach + (odd ? 1 : 0);
  m.a.assign(size_t(m.n * m.n), 0.f);
  const float r = (h.w + wide) / 2, half = std::max(0.f, h.half + longer - wide / 2);
  auto dist = [&](float x, float y) {
    const float u = std::fabs(x * h.ca + y * h.sa - h.mid) - half, v = std::fabs(-x * h.sa + y * h.ca - shift);
    return u > 0 ? std::sqrt(u * u + v * v) - r : v - r;
  };
  for (int j = 0; j < m.n; ++j)
    for (int i = 0; i < m.n; ++i) {
      const float x = i + 0.5f - m.n / 2.f, y = j + 0.5f - m.n / 2.f, d = dist(x, y);
      float& a = m.a[size_t(j * m.n + i)];
      if (d >= 0.71f) continue;
      if (d <= -0.71f) { a = 1; continue; }
      int in = 0;
      for (int q = 0; q < ss; ++q)
        for (int p = 0; p < ss; ++p) in += dist(x + (p + 0.5f) / ss - 0.5f, y + (q + 0.5f) / ss - 0.5f) <= 0;
      a = float(in) / float(ss * ss);
    }
}

// from covered to drawn: a steeper edge, then the alpha that gives that share of the LIGHT between the two colours
struct Tone {
  std::array<float, 257> draw{}, light{};  // by the covered share: the alpha, and the light it gives
  Tone(float steep, float ink, float on) {
    const float li = toLight(ink), lo = toLight(on);
    const bool apart = std::fabs(ink - on) > 0.08f;
    for (int i = 0; i <= 256; ++i) {
      const float c = std::clamp((i / 256.f - 0.5f) * steep + 0.5f, 0.f, 1.f);
      light[(size_t)i] = c;
      draw[(size_t)i] = apart ? std::clamp((toScreen(lo + (li - lo) * c) - on) / (ink - on), 0.f, 1.f) : c;
    }
  }
};
HandLook measure(const Shape& h, const Mask& m, const Tone& t, float shift, float wide) {
  HandLook r;
  float soft = 0, all = 0;
  for (float a : m.a) {
    const size_t i = size_t(a * 256 + 0.5f);
    const float d = t.draw[i];
    soft += 4 * d * (1 - d);
    all += d;
    r.light += t.light[i];
  }
  r.soft = all > 0 ? soft / all : 0;
  // both edges against the straight line, column by column in the straight part of the hand (the angle is at most 45 degrees)
  float sum = 0;
  int n = 0;
  for (int i = 0; i < m.n; ++i) {
    const float x = i + 0.5f - m.n / 2.f;
    if (std::fabs(x / h.ca - h.mid) > h.half - 0.3f) continue;
    float th = 0, at = 0;
    for (int j = 0; j < m.n; ++j) {
      const float l = t.light[size_t(m.a[size_t(j * m.n + i)] * 256 + 0.5f)];
      th += l;
      at += l * (j + 0.5f - m.n / 2.f);
    }
    if (th <= 0) continue;
    const float mid = (at / th - x * h.sa / h.ca) * h.ca, over = (th * h.ca - (h.w + wide)) / 2;
    sum += (mid - over) * (mid - over) + (mid + over) * (mid + over);
    n += 2;
  }
  r.uneven = n ? std::sqrt(sum / n) : 0;
  return r;
}

int gMade = 0;
struct Best { Mask m; Shape h; float shift = 0, wide = 0, longer = 0; };
// the pattern with the fewest soft pixels that keeps the hand's line, weight and place
Best search(float deg, float r0, float r1, int w, const Tone& t) {  // deg: 0..45
  ++gMade;
  Best b;
  b.h = {std::cos(deg * kRad), std::sin(deg * kRad), (r0 + r1) / 2, (r1 - r0) / 2, float(w), w, int(std::ceil(r1 + w / 2.f)) + 2};
  const float area = w * (r1 - r0) + 3.14159265f * w * w / 4;
  float least = 1e9f;
  Mask m;
  for (float s : {0.f, -0.125f, 0.125f, -0.25f, 0.25f})
    for (float wide : {0.f, -0.15f, 0.15f, -0.3f, 0.3f})
      for (float longer : {0.f, -0.25f, 0.25f}) {
        cover(b.h, s, wide, longer, 4, m);
        const HandLook k = measure(b.h, m, t, s, wide);
        const float bad = k.soft + k.uneven + 8 * std::fabs(k.light / area - 1) + 0.15f * std::fabs(s);
        if (bad < least) least = bad, b.shift = s, b.wide = wide, b.longer = longer;
      }
  cover(b.h, b.shift, b.wide, b.longer, 12, b.m);
  return b;
}

struct Fold { float deg; int quarter; bool flip; };  // deg 0..45, then mirrored at the diagonal (flip), then turned by quarters
Fold foldOf(float deg) {
  deg = std::fmod(std::fmod(deg, 360.f) + 360.f, 360.f);
  int q = std::min(3, int(deg / 90));
  float d = deg - 90 * q;
  return d > 45 ? Fold{90 - d, q, true} : Fold{d, q, false};
}
float bright(SkColor c) { return (0.299f * SkColorGetR(c) + 0.587f * SkColorGetG(c) + 0.114f * SkColorGetB(c)) / 255; }

sk_sp<SkImage> picture(float deg, float r0, float r1, int w, SkColor col, float on) {
  using Key = std::array<int, 8>;
  const float ink = bright(col);
  static std::map<Key, sk_sp<SkImage>> made;
  const Key key = {(int)std::lround(deg * 20), (int)std::lround(r0 * 8), (int)std::lround(r1 * 8), w, (int)std::lround(ink * 12), (int)std::lround(on * 12), (int)std::lround(sharp.hand * 10), (int)col};
  if (auto i = made.find(key); i != made.end()) return i->second;
  // the eight mirrored places come from one search, kept until another one is needed
  static std::map<Key, Mask> eighths;
  const Fold f = foldOf(deg);
  Key e = key;
  e[7] = 0;
  e[0] = (int)std::lround(f.deg * 20);
  auto it = eighths.find(e);
  const Tone t(sharp.hand, key[4] / 12.f, key[5] / 12.f);
  if (it == eighths.end()) {
    if (eighths.size() > 400) eighths.clear();
    it = eighths.emplace(e, search(f.deg, key[1] / 8.f, key[2] / 8.f, w, t).m).first;
  }
  const Mask& m = it->second;
  SkBitmap b;
  b.allocPixels(SkImageInfo::MakeN32Premul(m.n, m.n));  // in its colour: a plain copy to the screen
  for (int y = 0; y < m.n; ++y)
    for (int x = 0; x < m.n; ++x) {
      int u = x, v = y;  // back to the first eighth: the quarters first, then the diagonal
      for (int q = 0; q < f.quarter; ++q) { const int k = u; u = v; v = m.n - 1 - k; }
      if (f.flip) std::swap(u, v);
      const float a = t.draw[size_t(m.a[size_t(v * m.n + u)] * 256 + 0.5f)] * SkColorGetA(col);
      *b.getAddr32(x, y) = SkPreMultiplyColor(SkColorSetA(col, (U8CPU)std::lround(a)));
    }
  b.setImmutable();
  if (made.size() > 2000) made.clear();
  return made[key] = b.asImage();
}
bool plain(const SkMatrix& m) { return m.isScaleTranslate() && m.getScaleX() > 0 && std::fabs(m.getScaleX() - m.getScaleY()) < 1e-4f; }
}  // namespace

float handPlace(float deg) {
  const Fold f = foldOf(deg);
  float best = 0;
  for (float p : kPlaces) if (std::fabs(p - f.deg) < std::fabs(best - f.deg)) best = p;
  const float in = 90 * f.quarter + (f.flip ? 90 - best : best);
  return in + 360 * std::round((deg - in) / 360);
}

bool HandRest::move(float deg, double now) {
  if (deg == fAt) return fFree || fRest < 1;
  fAt = deg;
  // a change too small to see leaves a resting hand alone, so slow automation does not make it twitch
  if (!fFree && fRest >= 1 && std::fabs(deg - fHome) < 1.5f && handPlace(deg) == handPlace(fHome)) return false;
  if (!fFree && fRest >= 1) fLast = now;
  fFree = true;
  fMoved = now;
  return true;
}
bool HandRest::step(double now, double wait) {
  const float was = fRest, dt = (float)std::clamp(now - fLast, 0.0, 0.064);
  fLast = now;
  if (fFree && now - fMoved >= wait) fFree = false, fHome = fAt;
  const float to = fFree ? 0.f : 1.f;
  fRest = Tween::instant ? to : to > fRest ? std::min(1.f, fRest + dt / 0.12f) : std::max(0.f, fRest - dt / 0.06f);
  changed = fRest != was;
  return fFree || fRest < 1;
}
float HandRest::at() const {
  const float home = fFree ? fAt : fHome, k = fRest * fRest * (3 - 2 * fRest);
  return home + (handPlace(home) - home) * k;
}

float handPixels(const SkCanvas* c, float w) { return std::max(w * c->getTotalMatrix().getScaleX() < 1.25f ? 1.f : 2.f, std::round(w * c->getTotalMatrix().getScaleX())); }
SkPoint handHub(const SkCanvas* c, SkPoint hub, float w) {
  const SkMatrix m = c->getTotalMatrix();
  if (!plain(m)) return hub;
  const float o = int(handPixels(c, w)) % 2 ? 0.5f : 0.f;
  const SkPoint p = m.mapPoint(hub);
  return {(std::round(p.x() - o) + o - m.getTranslateX()) / m.getScaleX(), (std::round(p.y() - o) + o - m.getTranslateY()) / m.getScaleY()};
}

void drawHand(SkCanvas* c, SkPoint hub, float deg, float r0, float r1, float w, SkColor ink, SkColor on, bool still) {
  const SkMatrix m = c->getTotalMatrix();
  SkPaint p;
  p.setColor(ink);
  if (!still || !plain(m)) {
    // drawn on the screen's own scale a light line looks thinner than it is: a tenth more, so it keeps its weight when it rests
    const float a = deg * kRad, wide = plain(m) ? handPixels(c, w) / m.getScaleX() : w;
    p.setAntiAlias(true);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeWidth(wide * (bright(ink) > bright(on) ? 1.1f : 1.f));
    c->drawLine(hub.x() + std::cos(a) * r0, hub.y() + std::sin(a) * r0, hub.x() + std::cos(a) * r1, hub.y() + std::sin(a) * r1, p);
    return;
  }
  const float s = m.getScaleX();
  const int px = (int)handPixels(c, w);
  const SkPoint q = m.mapPoint(handHub(c, hub, w));
  const sk_sp<SkImage> i = picture(deg, r0 * s, r1 * s, px, ink, bright(on));
  if (!i) return;
  c->save();
  c->setMatrix(SkMatrix::Translate(std::round(q.x() - i->width() / 2.f), std::round(q.y() - i->height() / 2.f)));
  c->drawImage(i, 0, 0, SkSamplingOptions(SkFilterMode::kNearest));
  c->restore();
}

HandLook handLook(float deg, float r0, float r1, int w, float ink, float on) {
  const Tone t(sharp.hand, ink, on);
  const Best b = search(foldOf(deg).deg, r0, r1, w, t);
  HandLook k = measure(b.h, b.m, t, b.shift, b.wide);
  k.light /= w * (r1 - r0) + 3.14159265f * w * w / 4;
  return k;
}
int handsMade() { return gMade; }

}  // namespace fn::ui
