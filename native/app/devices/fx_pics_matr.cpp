// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Material's picture. The sixteen bars are the tones of what it is made of, from the engine's own table
// (engine/core/material_body.h): where a bar stands is its pitch, how tall it is how loud, how far its tail reaches how long it
// rings. Above them one piece of the sound, as it comes in (grey) and as it is read back (colour): bigger stretches it.
#include <algorithm>
#include <cmath>

#include "../../engine/core/material_body.h"
#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
namespace mt = al::matr;
struct Frame {
  float L = 10, R, T = 34, M = 62, F, B;  // the piece stands around M, the bars on F
  double size, ring, amount;
  int body;
  Frame(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    R = z.width() - 10; B = z.height() - 24; F = B - 2;
    size = clampd(v("size"), -100, 100); ring = clampd(v("ring", 50), 0, 100); amount = clampd(v("amount", 40) / 100, 0, 1);
    body = mt::bodyOf(v.text("body", "wood"));
  }
  float x(double hz) const { return L + (R - L) * (float)clampd(std::log(hz / 40) / std::log(20000. / 40), 0, 1); }
  float high(int m) const { return (F - M - 40) * (float)(mt::modeLevel(m) * (.12 + .88 * amount)); }
};

void paint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Frame F(a.d, a.s, z);
  const double r = mt::sizeRatio(F.size);
  // one piece: a bump with a few waves in it; read at r times the speed it is 1 / r as wide
  for (int which = 0; which < 2; ++which) {
    const double wide = (F.R - F.L) * .3 * (which ? 1 / r : 1), mid = (F.L + F.R) / 2;
    SkPathBuilder p;
    for (int i = 0; i <= 120; ++i) {
      const double u = i / 120., e = std::pow(std::sin(M_PI * u), 2);
      const float x = (float)(mid + (u - .5) * wide), y = F.M - (float)(20 * e * std::sin(2 * M_PI * 3 * u));
      if (i) p.lineTo(x, y); else p.moveTo(x, y);
    }
    c->drawPath(p.detach(), stroke(which ? a.col : white(.3f), which ? 2 : 1.4f));
  }
  const mt::Body& b = mt::body(F.body);
  c->drawRect(SkRect::MakeLTRB(F.L, F.F, F.R, F.F + 1), fill(white(.2f)));
  for (int m = 0; m < mt::kModes; ++m) {
    const double hz = mt::modeHz(b, m, F.size);
    if (hz >= 20000) continue;
    const float x = F.x(hz), h = F.high(m), tail = (float)clampd(mt::modeSecs(b, hz, F.ring) * 40, 1, 90);
    SkPathBuilder p;
    p.moveTo(x, F.F - h); p.lineTo(std::min(F.R, x + tail), F.F); p.lineTo(x, F.F); p.close();
    c->drawPath(p.detach(), fill(withAlpha(a.col, .1f + .2f * (float)F.amount)));
    c->drawRect(SkRect::MakeLTRB(x - 1.5f, F.F - h, x + 1.5f, F.F), fill(withAlpha(a.col, .35f + .65f * (float)F.amount)));
  }
  if (a.under) return;
  text(c, a, "One piece of your sound", F.L, 16, white(.75f), 9.5f);
  text(c, a, "What it is made of: pitch across, ring to the right", F.L, F.M + 34, white(.75f), 9.5f);
  const float y = z.height() - 7;
  text(c, a, F.size == 0 ? std::string("Own size") : fmt(F.size > 0 ? "%.0f %% bigger" : "%.0f %% smaller", std::fabs(F.size)), F.L, y, num::kPitch, 10);
  text(c, a, "Rings " + num::ms(mt::modeSecs(b, mt::modeHz(b, 0, F.size), F.ring)), (F.L + F.R) / 2, y, num::kTime, 10, 1);
  text(c, a, "Lowest " + num::hz(mt::modeHz(b, 0, F.size)), F.R, y, white(.8f), 10, 2);
}

void handles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Frame F(d, s, z);
  const mt::Body& b = mt::body(F.body);
  const double size = F.size, amount = F.amount, ring = F.ring;
  const float span = F.R - F.L;
  o.push_back(handle("body", F.x(mt::modeHz(b, 0, size)), F.F - F.high(0), SK_ColorWHITE, "Size, and up for more material", {"size", "amount"},
                     [size, amount, span](DeviceState& s, SkPoint, SkPoint go) {
                       s.v["size"] = std::round(clampd(size - go.x() / span * 500, -100, 100));
                       s.v["amount"] = std::round(clampd((amount - go.y() / 70) * 100, 0, 100));
                     }));
  const double hz = mt::modeHz(b, 0, size);
  const float tail = (float)clampd(mt::modeSecs(b, hz, ring) * 40, 1, 90);
  o.push_back(handle("ring", std::min(F.R, F.x(hz) + tail + 6), F.F - 4, num::kTime, "Ring", {"ring"},
                     [ring](DeviceState& s, SkPoint, SkPoint go) { s.v["ring"] = std::round(clampd(ring + go.x(), 0, 100)); }));
}
}  // namespace

void matrPics(std::map<std::string, InstPic>& o) { o["matr"] = {300, paint, handles}; }
}  // namespace fn::dev
