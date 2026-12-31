// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Detail's picture. A spectrum: grey is the input, the device's colour what the render adds. The levels were worked out
// with the render (engine/core/dev_detail.h: Bands), so nothing is measured while it plays. One dot per dial, where in the
// spectrum it works; up is more. At the top: how far the render is (detail_state.h).
#include <algorithm>
#include <cmath>

#include "devices/detail_state.h"
#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr int kBands = 28;  // as Bands::B; the report: input peak, a render is heard, input levels, added levels (dB)
struct Dot { const char *key, *name; double hz; };
constexpr Dot kDots[] = {{"war", "Warmth", 260}, {"tex", "Inner detail", 800}, {"cla", "Clarity", 2300}, {"sha", "Sharpen", 4800}, {"cru", "Crunch", 8800}, {"air", "New highs", 16500}};

struct Box {
  float L, R, T, B;
  explicit Box(SkSize z) : L(12), R(z.width() - 12), T(24), B(z.height() - 18) {}
  float x(double hz) const { return L + (R - L) * (float)(std::log(clampd(hz, 20, 24000) / 20) / std::log(1200.)); }
  float y(double db) const { return T + (B - T) * (float)(clampd(-db, 0, 96) / 96); }
  float dial(double pct) const { return B - (B - T - 6) * (float)(clampd(pct, 0, 300) / 300); }
};

void detailPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Box X(z);
  const V v{a.d, a.s};
  for (double hz : {100., 1000., 10000.}) {
    vline(c, X.x(hz), X.T, X.B, stroke(white(.06f), 1));
    text(c, a, num::hz(hz), X.x(hz), X.B + 12, white(.35f), 8, 1);
  }
  hline(c, X.dial(100), X.L, X.R, stroke(white(.14f), 1, true, 2, 3));
  text(c, a, "100 %", X.L, X.dial(100) - 3, white(.3f), 8, 0);
  for (const Dot& d : kDots) {
    const float px = X.x(d.hz), py = X.dial(v(d.key, 0));
    if (py < X.B - 1) c->drawLine(px, X.B, px, py, stroke(withAlpha(a.col, .55f), 2));
  }
  if (a.thumb) return;
  text(c, a, "Added detail", X.L, 14, a.col, 9.5f, 0, true);
  const auto it = detail::states().find(a.s.id);
  const detail::State s = it == detail::states().end() ? detail::State{} : it->second;
  text(c, a, detail::words(s), X.L + 72, 14, s.recorded && s.ready >= 1 ? white(.6f) : fxc::kAmber, 9, 0);  // the window has buttons at the right
}

bool detailTold(const std::vector<float>& r) { return r.size() >= 2 + 2 * kBands && r[1] > .5f && r[0] > kQuiet; }
void detailMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 2 + 2 * kBands) return;
  const Box X(z);
  std::vector<Drop> now(2 * kBands);
  for (int i = 0; i < 2 * kBands; ++i) now[(size_t)i] = {a.heard->rep(1) > .5 && a.heard->rep(0) > kQuiet ? a.heard->rep((size_t)(2 + i)) : -120, 60};
  const std::vector<double>& db = falling(a, now);
  auto line = [&](int from) {
    SkPathBuilder p;
    for (int i = 0; i < kBands; ++i) {
      const float px = X.x(20 * std::pow(1200., (i + .5) / kBands)), py = X.y(db[(size_t)(from + i)]);
      if (i) p.lineTo(px, py); else p.moveTo(px, py);
    }
    return p;
  };
  c->save();
  c->clipRect(SkRect::MakeLTRB(X.L, X.T, X.R, X.B));
  SkPathBuilder in = line(0), add = line(kBands);
  c->drawPath(in.detach(), stroke(white(.45f), 1.2f));
  const float l = X.x(20 * std::pow(1200., .5 / kBands)), r = X.x(20 * std::pow(1200., (kBands - .5) / kBands));
  SkPathBuilder under = add;
  under.lineTo(r, X.B).lineTo(l, X.B).close();
  c->drawPath(under.detach(), fill(withAlpha(a.col, .22f)));
  c->drawPath(add.detach(), stroke(a.col, 1.6f));
  c->restore();
}

void detailHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Box X(z);
  const V v{d, s};
  for (const Dot& q : kDots) {
    const double now = v(q.key, 0);
    const char* key = q.key;
    o.push_back(handle(key, X.x(q.hz), X.dial(now), d.color, fmt("%s %.0f %%", q.name, now), {key},
                       [X, key](DeviceState& s, SkPoint p, SkPoint) { s.v[key] = std::round(clampd((X.B - p.y()) / (X.B - X.T - 6), 0, 1) * 300); }));
  }
}
}  // namespace

void detailPics(std::map<std::string, InstPic>& o) {
  InstPic p{300, detailPaint, detailHandles};
  p.told = detailTold;
  p.move = detailMove;
  o["detail"] = p;
}
}  // namespace fn::dev
