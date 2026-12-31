// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the sound picture of an effect (sound_view.h).
#include "devices/sound_view.h"

#include <algorithm>
#include <cmath>

#include "devices/inst_pics_kit.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"

namespace fn::dev {

namespace {
constexpr float kSilent = 3e-4f;  // -70 dB
constexpr SkColor kGround = 0xff0e0f10, kMiddle = 0xff2d2e2f;  // colour: the well of the flat look
bool loud(const std::array<float, 4>& p) { return std::max({-p[0], p[1], -p[2], p[3]}) > kSilent; }
}  // namespace

void SoundView::clear() {
  fAt.clear();
  fSeen = -1;
  fLoud = 0;
}

bool SoundView::feed(const std::vector<float>& report) {
  const int sent = report.empty() ? 0 : (int)(report.size() - 1) / 4;
  if (sent < 1) return false;
  const long long count = (long long)report[0];
  long long fresh = fSeen < 0 || count < fSeen ? std::min<long long>(count, sent) : count - fSeen;
  fSeen = count;
  if (fresh <= 0) return false;
  const bool was = fLoud > 0;
  // more went by than a report holds: the gap is filled with its oldest point, so time stays where it is
  fresh = std::min<long long>(fresh, kPoints);
  bool now = false;
  for (long long i = fresh; i > 0; --i) {
    const int k = sent - (int)std::min<long long>(i, sent);
    std::array<float, 4> p{};
    for (int j = 0; j < 4; ++j) p[(size_t)j] = report[(size_t)(1 + 4 * k + j)];
    if (loud(p)) { ++fLoud; now = true; }
    fAt.push_back(p);
  }
  if ((int)fAt.size() > kPoints) {
    const auto to = fAt.begin() + ((int)fAt.size() - kPoints);
    for (auto i = fAt.begin(); i != to; ++i) if (loud(*i)) --fLoud;
    fAt.erase(fAt.begin(), to);
  }
  return was || now;
}

float SoundView::top() const {
  float m = 0;
  for (const auto& p : fAt) m = std::max({m, -p[0], p[1], -p[2], p[3]});
  return m;
}

void SoundView::paint(SkCanvas* c, const SkRect& r, const PicArgs& a, bool delta, float louder) const {
  using namespace pic;
  c->drawRect(r, fill(kGround));
  const float head = 18, mid = (r.top() + head + r.bottom()) / 2, half = (r.bottom() - r.top() - head) / 2 - 3;
  c->drawRect(SkRect::MakeLTRB(r.left(), mid - .5f, r.right(), mid + .5f), fill(kMiddle));
  // one point of the wave for every pixel of the screen
  const float px = std::max(1.f, c->getTotalMatrix().getMaxScale());
  const int n = std::max(2, (int)(r.width() * px));
  // quiet sound is shown bigger, in whole steps so it does not breathe; over 0 dB everything shrinks to fit
  const float peak = top();
  float zoom = peak > 1 ? 1 / peak : 1;
  while (zoom >= 1 && zoom < 16 && peak > kSilent && peak * zoom * 2 <= 1) zoom *= 2;
  std::vector<std::array<float, 4>> col((size_t)n, std::array<float, 4>{});
  const double per = (double)kPoints / n, from = (double)fAt.size() - kPoints;  // the newest point stands at the right edge
  for (int x = 0; x < n; ++x) {
    const double a = from + x * per, b = a + per;
    const int i0 = std::max(0, (int)std::floor(a)), i1 = std::min((int)fAt.size(), std::max((int)std::floor(a) + 1, (int)std::ceil(b)));
    for (int i = i0; i < i1; ++i) {
      const auto& p = fAt[(size_t)i];
      auto& q = col[(size_t)x];
      q = {std::min(q[0], p[0]), std::max(q[1], p[1]), std::min(q[2], p[2]), std::max(q[3], p[3])};
    }
  }
  auto shape = [&](auto lo, auto hi, SkColor colour) {
    SkPathBuilder p;
    const float step = r.width() / (float)(n - 1), thin = .5f / px;
    for (int x = 0; x < n; ++x) {
      const float y = mid - std::min(1.f, std::max(0.f, hi(col[(size_t)x]) * zoom)) * half - thin;
      if (x) p.lineTo(r.left() + step * x, y); else p.moveTo(r.left(), y);
    }
    for (int x = n - 1; x >= 0; --x) p.lineTo(r.left() + step * x, mid - std::max(-1.f, std::min(0.f, lo(col[(size_t)x]) * zoom)) * half + thin);
    p.close();
    c->drawPath(p.detach(), fill(colour));
  };
  using P = const std::array<float, 4>&;
  if (!fAt.empty()) {
    if (delta) shape([](P p) { return p[2]; }, [](P p) { return p[3]; }, kSame);
    else {
      shape([](P p) { return p[0]; }, [](P p) { return p[1]; }, kTaken);
      shape([](P p) { return p[2]; }, [](P p) { return p[3]; }, kAdded);
      shape([](P p) { return std::max(p[0], p[2]); }, [](P p) { return std::min(p[1], p[3]); }, kSame);
    }
  }
  const float y = r.top() + 12;
  if (!a.s.on) { text(c, a, "Off", r.centerX(), mid - 6, white(.6f), 10, 1); return; }
  if (!fLoud) text(c, a, "Play to see sound", r.centerX(), mid - 6, white(.6f), 10, 1);
  float x = r.left() + 6;
  if (delta) x += text(c, a, "Only what it changes", x, y, white(.85f), 9.5f);
  else for (const auto& [word, colour] : {std::pair<const char*, SkColor>{"Taken", kTaken}, {"Added", kAdded}, {"Same", kSame}}) {
    c->drawRect(SkRect::MakeXYWH(x, y - 6, 6, 6), fill(colour));
    x += 9;
    x += text(c, a, word, x, y, white(.75f), 9.5f) + 8;
  }
  std::string say = zoom > 1 ? fmt("%.0f times bigger", zoom) : "";
  if (!delta && fLoud && std::fabs(louder) >= .05f) say = fmt("%+.1f dB", louder) + (say.empty() ? "" : "   " + say);
  if (!say.empty()) text(c, a, say, r.right() - 6, r.bottom() - 5, white(.75f), 9.5f, 2);  // at the foot: the twin button has the corner
}

}  // namespace fn::dev
