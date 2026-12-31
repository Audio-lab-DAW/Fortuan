// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Strip's picture for Vocal and Master (30 Dec 2026; engine/core/dev_strip.h). Six tiles in the order the sound goes
// through them, each with a small drawing of its own that moves with its dial: pull a tile up or down. While sound passes, a tile
// that works is lit. Drums keeps the Drum Bus's picture (fx_pics2.cpp).
#include <algorithm>
#include <cmath>

#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
InstPic gBus;  // the Drum Bus's own picture
struct Tile { const char *key, *name; bool both; };
constexpr Tile kTile[2][6] = {{{"clean", "Clean", false}, {"ess", "De-Ess", false}, {"even", "Even", false}, {"body", "Body", true}, {"air", "Air", false}, {"room", "Space", false}},
                              {{"low", "Low", false}, {"tilt", "Tilt", true}, {"glue", "Glue", false}, {"warm", "Warm", false}, {"wide", "Wide", false}, {"loud", "Loud", false}}};
int jobOf(const DeviceDef& d, const DeviceState& s) { const std::string j = V{d, s}.text("job", "drums"); return j == "vocal" ? 0 : j == "master" ? 1 : -1; }
SkRect tileAt(SkSize z, int i) {
  const float w = (z.width() - 20 - 12) / 3, h = (z.height() - 26 - 10 - 6) / 2;
  return SkRect::MakeXYWH(10 + (w + 6) * (float)(i % 3), 26 + (h + 6) * (float)(i / 3), w, h);
}
// the drawing of one step in `r`, `v` from 0 to 1 (Body, Tilt: from -1)
void sketch(SkCanvas* c, const SkRect& r, int job, int i, float v, SkColor col) {
  const float L = r.left() + 7, R = r.right() - 7, M = r.centerX(), C = r.centerY() + 4, H = r.height() * .26f, W = R - L;
  const SkPaint line = stroke(col, 1.8f), faint = stroke(white(.22f), 1.2f);
  const auto curve = [&](auto&& f) { SkPathBuilder b; for (int k = 0; k <= 32; ++k) { const float t = (float)k / 32, y = C - H * (float)f(t); if (k) b.lineTo(L + W * t, y); else b.moveTo(L, y); } c->drawPath(b.detach(), line); };
  switch (job * 6 + i) {
    case 0: return curve([&](float t) { return t < v * .45f ? .2f - 1.2f * (1 - t / std::max(.01f, v * .45f)) : .2f; });
    case 1:  // sharp teeth that get blunt
      return curve([&](float t) { const float q = t * 5 - std::floor(t * 5); return (q < .5f ? q * 4 - 1 : 3 - q * 4) * (1 - .85f * v); });
    case 2:  // a loud and a soft word that come to one height
      for (int k = 0; k < 4; ++k) { const float was = k % 2 ? .3f : 1.f, y = was + (.72f - was) * v, x = L + W * ((float)k + .5f) / 4; c->drawLine(x, C - H * y, x, C + H * y, stroke(col, 5)); }
      return;
    case 3: return curve([&](float t) { const float q = (t - .35f) / .16f; return v * std::exp(-q * q); });
    case 4: return curve([&](float t) { return -.3f + 1.3f * v / (1 + std::exp(-(t - .7f) * 16)); });
    case 5:  // echoes of a line that stand further and further off
      for (int k = 0; k < 7; ++k) { const float x = L + W * (float)k / 6.5f, h = k ? H * v * std::pow(.8f, (float)k) : H; c->drawLine(x, C - h, x, C + h, k ? stroke(withAlpha(col, .9f - .1f * (float)k), 1.8f) : stroke(SK_ColorWHITE, 1.8f)); }
      return;
    case 6: {  // left and right come together
      const float d = W * .2f * (1 - v), q = H * .75f;
      c->drawCircle(M - d, C, q, line); c->drawCircle(M + d, C, q, line);
      return;
    }
    case 7: c->drawLine(L, C, R, C, faint); c->drawLine(L, C + H * v, R, C - H * v, line); c->drawCircle(M, C, 3, fill(col)); return;
    case 8:  // blocks that close up
      for (int k = 0; k < 3; ++k) { const float g = 9 * (1 - v), w = (W - 18) / 3, x = M + ((float)k - 1) * (w + g); c->drawRRect(cornered(SkRect::MakeLTRB(x - w / 2, C - H * .7f, x + w / 2, C + H * .7f), 2), fill(withAlpha(col, k == 1 ? .95f : .6f))); }
      return;
    case 9: return curve([&](float t) { const float s = std::sin(6.2831853f * t), k = 1 + 5 * v; return std::tanh(k * s + .25f * v) / std::tanh(k); });
    case 10:  // two arcs that open
      for (int k = -1; k <= 1; k += 2) { const float a = 12 + 38 * v, q = H * 1.05f; c->drawArc(SkRect::MakeLTRB(M - q * 1.3f, C - q, M + q * 1.3f, C + q), k > 0 ? -a : 180 - a, 2 * a, false, line); }
      c->drawCircle(M, C, 2.5f, fill(col));
      return;
    default: {  // it grows up to the ceiling
      const float top = C - H * 1.05f, y = C + H - (C + H - top - 2) * (.25f + .75f * v);
      hline(c, top, L, R, faint);
      for (int k = 0; k < 5; ++k) { const float x = L + W * ((float)k + .5f) / 5, h = (k % 2 ? .8f : 1.f); c->drawRect(SkRect::MakeLTRB(x - 3, std::max(top + 2, C + H - (C + H - y) * h * (1 + .4f * v)), x + 3, C + H), fill(col)); }
    }
  }
}
double valueOf(const V& v, const Tile& t) { return clampd(v(t.key, 0), t.both ? -100 : 0, 100); }

void paint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) {
  const int job = jobOf(a.d, a.s);
  if (job < 0) { gBus.paint(c, z, a, u); return; }
  const V v{a.d, a.s};
  text(c, a, job ? "Master" : "Vocal", 10, 14, a.col, 9.5f, 0, true);
  for (int i = 0; i < 6; ++i) {
    const Tile& t = kTile[job][i];
    const SkRect r = tileAt(z, i);
    const double x = valueOf(v, t);
    c->drawRRect(cornered(r, 5), fill(white(.05f)));
    if (a.thumb) { sketch(c, r, job, i, (float)x / 100, x ? a.col : white(.35f)); continue; }
    sketch(c, r, job, i, (float)x / 100, x ? a.col : white(.35f));
    text(c, a, t.name, r.left() + 7, r.top() + 12, white(x ? .75f : .45f), 9, 0, true);
    text(c, a, x ? fmt(t.both ? "%+.0f" : "%.0f", x) : "off", r.right() - 7, r.top() + 12, white(x ? .6f : .35f), 9, 2);
  }
}
void handles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi& u, std::vector<PicHandle>& o) {
  const int job = jobOf(d, s);
  if (job < 0) { gBus.handles(d, s, z, u, o); return; }
  const V v{d, s};
  for (int i = 0; i < 6; ++i) {
    const Tile& t = kTile[job][i];
    const SkRect r = tileAt(z, i);
    const double was = valueOf(v, t);
    const std::string key = t.key;
    PicHandle h = handle(t.key, r.centerX(), r.centerY(), d.color, std::string(t.name) + " " + fmt(t.both ? "%+.0f%%" : "%.0f%%", was), {key}, [=, both = t.both, per = 100 / (r.height() * .9f)](DeviceState& q, SkPoint, SkPoint by) { q.v[key] = clampd(std::round(was - by.y() * per * (both ? 2 : 1)), both ? -100 : 0, 100); });
    h.look = PicHandle::Box;
    h.box = r;
    o.push_back(std::move(h));
  }
}
// the engine tells {the peaks in and out, then what each step does now: dB taken, or how much it adds}
bool told(const std::vector<float>& r) { return r.size() == 8 ? std::max(r[0], r[1]) > kQuiet : gBus.told(r); }
void move(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) {
  const int job = jobOf(a.d, a.s);
  if (job < 0) { if (a.heard->report.size() != 8) gBus.move(c, z, a, u); return; }
  if (a.heard->report.size() != 8) return;
  const V v{a.d, a.s};
  std::vector<Drop> now;
  for (int i = 0; i < 6; ++i) {
    const double w = std::fabs(a.heard->rep((size_t)(2 + i))), set = valueOf(v, kTile[job][i]);
    const bool db = job ? i == 2 || i == 5 : i < 3, adds = job ? i == 3 || i == 4 : i == 5;
    now.push_back({!set ? 0 : db ? clampd(w / 9, 0, 1) : adds ? litOf(w) * .8 : litOf(a.heard->rep(1)) * .5, 1.5});
  }
  const auto& lit = falling(a, now);
  for (int i = 0; i < 6; ++i) if (lit[(size_t)i] > .02) {
    const SkRect r = tileAt(z, i);
    c->drawRect(SkRect::MakeXYWH(r.left() + 7, r.bottom() - 6, (r.width() - 14) * (float)lit[(size_t)i], 2.5f), fill(white(.85f)));
  }
}
}  // namespace

void stripPics(std::map<std::string, InstPic>& o) {
  InstPic& p = o["dbus"];
  gBus = p;
  p.width = 262;
  p.paint = paint;
  p.handles = handles;
  p.told = told;
  p.move = move;
}
}  // namespace fn::dev
