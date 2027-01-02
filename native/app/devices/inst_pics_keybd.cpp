// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the picture of Keys (type "keybd"; instruments/keybd.cpp). Each of its four keyboards shows the part that makes
// its sound: the organ's nine drawbars, the tine in front of its pickup, the string with its mute, the tape between two reels.
// Under it stand the keys; the ones that sound are lit, as loud as they sound. Beside them the horn of the turning speaker.
#include <algorithm>
#include <cmath>

#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr int kFirst = 24, kKeys = 73;  // C1 to C7
constexpr const char* kBar[9] = {"d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9"};
constexpr const char* kFoot[9] = {"16", "5\xE2\x85\x93", "8", "4", "2\xE2\x85\x94", "2", "1\xE2\x85\x97", "1\xE2\x85\x93", "1"};
constexpr SkColor kCap[9] = {0xff8a5a3c, 0xff8a5a3c, 0xfff0ece2, 0xfff0ece2, 0xff4a4a52, 0xfff0ece2, 0xff4a4a52, 0xff4a4a52, 0xfff0ece2};  // colour: a drawbar organ's brown, white and black caps
constexpr SkColor kSteel = 0xffc4ccd6, kAmberWool = 0xffb06a3a, kWoolBrown = 0xff6b4a33;  // colour: steel, wool and tape

SkColor blend(SkColor a, SkColor b, float t) {
  const auto q = [&](int x, int y) { return (U8CPU)std::lround((float)x + (float)(y - x) * t); };
  return SkColorSetRGB(q(SkColorGetR(a), SkColorGetR(b)), q(SkColorGetG(a), SkColorGetG(b)), q(SkColorGetB(a), SkColorGetB(b)));
}
int kindOf(const DeviceDef& d, const DeviceState& s) {
  const std::string k = V{d, s}.text("kind", "organ");
  return k == "epiano" ? 1 : k == "clav" ? 2 : k == "tape" ? 3 : 0;
}
struct Room {
  float w, h, L = 14, R, T = 34, B, keysT;
  explicit Room(SkSize z) : w(z.width()), h(z.height()), R(z.width() - 14) { keysT = h - 34; B = keysT - 16; }
  float mid() const { return (T + B) / 2; }
  // the drawbars
  float bx(int i) const { return L + (R - L) * ((float)i + .5f) / 9; }
  float y0() const { return T + 10; }
  float step() const { return (B - 14 - y0()) / 8; }
  float by(double v) const { return y0() + step() * (float)v; }
  // along the tine, the string and the tape: 0 to 100
  float x(double v) const { return L + 40 + (R - L - 90) * (float)v / 100; }
  double at(float px) const { return clampd(std::round((px - L - 40) / (R - L - 90) * 100), 0, 100); }
  float up(double v) const { return B - (B - T) * (float)v / 100; }
  double upAt(float py) const { return clampd(std::round((B - py) / (B - T) * 100), 0, 100); }
};

void keys(SkCanvas* c, const PicArgs& a, const Room& G, const std::vector<float>* r) {
  const float W = (G.R - G.L) / 43, T = G.keysT, H = 24;
  static constexpr int kWhite[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
  float lit[kKeys] = {};
  if (r) for (size_t i = 2; i < r->size(); ++i) {
    const int p = (int)std::floor((*r)[i]) - kFirst;
    if (p >= 0 && p < kKeys) lit[p] = std::max(lit[p], .35f + .65f * ((*r)[i] - std::floor((*r)[i])));
  }
  for (int black = 0; black < 2; ++black) for (int i = 0; i < kKeys; ++i) {
    const int o = i / 12, n = i % 12, q = kWhite[n];
    if ((q < 0) != (black == 1) || (r && lit[i] <= 0)) continue;
    const float x = G.L + W * (float)(o * 7 + (q >= 0 ? q : kWhite[n - 1])) + (q < 0 ? W * .7f : 0);
    const SkRect k = q >= 0 ? SkRect::MakeXYWH(x + .5f, T, W - 1, H) : SkRect::MakeXYWH(x, T, W * .6f, H * .6f);
    c->drawRect(k, fill(r ? blend(q >= 0 ? 0xffd9d9de : 0xff303038, a.col, lit[i]) : q >= 0 ? 0xffd9d9de : 0xff303038));  // colour: piano keys
  }
}
void horn(SkCanvas* c, const PicArgs& a, const Room& G, double turn) {  // from above
  const float x = G.R - 40, y = 17;
  c->drawCircle(x, y, 10, fill(wellGround(0xff16151a)));  // colour: the well's own ground
  c->drawCircle(x, y, 10, stroke(white(.3f), 1.2f));
  const float s = (float)std::sin(6.283185307 * turn), k = (float)std::cos(6.283185307 * turn);
  SkPathBuilder b;
  b.moveTo(x - 1.5f * k, y - 1.5f * s).lineTo(x + 8 * s - 4 * k, y - 8 * k - 4 * s).lineTo(x + 8 * s + 4 * k, y - 8 * k + 4 * s).lineTo(x + 1.5f * k, y + 1.5f * s).close();
  c->drawPath(b.detach(), fill(a.col));
}

void bars(SkCanvas* c, const PicArgs& a, const Room& G, const V& v) {
  c->drawRRect(cornered(SkRect::MakeLTRB(G.L, G.T - 4, G.R, G.y0()), 3), fill(white(.14f)));
  for (int i = 0; i < 9; ++i) {
    const float x = G.bx(i), y = G.by(v(kBar[i], 0)), w = (G.R - G.L) / 9 * .32f;
    c->drawRect(SkRect::MakeLTRB(x - w * .55f, G.y0(), x + w * .55f, y), fill(white(.3f)));
    for (int k = 1; k <= (int)std::lround(v(kBar[i], 0)); ++k) c->drawLine(x - w * .3f, G.by(k) - 5, x + w * .3f, G.by(k) - 5, stroke(SkColorSetARGB(150, 0, 0, 0), 1));  // its marks, 1 to 8
    c->drawRRect(cornered(SkRect::MakeLTRB(x - w, y - 1, x + w, y + 12), 3), fill(kCap[i]));
    text(c, a, kFoot[i], x, G.T + 6, white(.6f), 8.5f, 1);
  }
}
void tine(SkCanvas* c, const PicArgs& a, const Room& G, const V& v, float swing) {
  const bool reed = v.text("ep", "tine") == "reed";
  const float y = G.mid(), tip = G.x(v("ring", 60)), px = tip + 12 + 34 * (float)(1 - v("bark", 40) / 100);
  c->drawRRect(cornered(SkRect::MakeXYWH(G.L, y - 16, 20, 32), 3), fill(white(.35f)));  // where it is held
  SkPathBuilder b;
  b.moveTo(G.L + 20, y).quadTo((G.L + tip) / 2, y, tip, y + swing);
  c->drawPath(b.detach(), stroke(kSteel, reed ? 5 : 3));
  const float s = G.L + 26 + (tip - G.L - 40) * (float)v("bell", 40) / 100;  // its tuning spring: the bell
  for (int i = 0; i < 4; ++i) c->drawLine(s + 3.f * (float)i, y - 6, s + 3.f * (float)i, y + 6, stroke(a.col, 1.6f));
  c->drawRRect(cornered(SkRect::MakeXYWH(px, y - 15, 22, 30), 3), fill(withAlpha(a.col, .3f)));
  c->drawRRect(cornered(SkRect::MakeXYWH(px, y - 15, 22, 30), 3), stroke(a.col, 1.4f));
  c->drawRect(SkRect::MakeXYWH(px - 4, y - 4, 4, 8), fill(a.col));
}
void string(SkCanvas* c, const PicArgs& a, const Room& G, const V& v, float swing) {
  const float y = G.mid() + 6, m = G.x(100 - v("mute", 0));
  const std::string pick = v.text("pick", "both");
  for (int i = 0; i < 2; ++i) {
    const float x = G.L + (G.R - G.L) * (i ? .28f : .46f);
    const bool on = pick != (i ? "neck" : "bridge");
    c->drawRRect(cornered(SkRect::MakeXYWH(x - 7, y + 9, 14, 20), 3), fill(withAlpha(a.col, on ? .6f : .12f)));
    if (on) text(c, a, i && pick == "against" ? "\xE2\x88\x92" : "+", x, y + 23, SK_ColorWHITE, 11, 1, true);
  }
  SkPathBuilder b;
  b.moveTo(G.L, y).quadTo((G.L + m) / 2, y + swing * 2, m, y).lineTo(G.R, y);
  c->drawPath(b.detach(), stroke(kSteel, 2));
  for (int i = 0; i < 5; ++i) c->drawLine(m + 5.f * (float)i, y - 9, m + 5.f * (float)i + 3, y + 9, stroke(kAmberWool, 3));
  const float hy = y - 8 - 26 * (float)v("bite", 55) / 100, hx = G.L + 34;  // the hammer that throws the string down
  SkPathBuilder h;
  h.moveTo(hx - 8, hy - 14).lineTo(hx + 8, hy - 14).lineTo(hx + 8, hy - 6).lineTo(hx, hy + 2).lineTo(hx - 8, hy - 6).close();
  c->drawPath(h.detach(), fill(white(.7f)));
}
void tape(SkCanvas* c, const PicArgs& a, const Room& G, const V& v, double turn) {
  const float y = G.mid() + 14, r = std::min(26.f, (G.B - G.T) * .26f), age = (float)v("age", 30) / 100;
  for (int i = 0; i < 2; ++i) {
    const float x = i ? G.R - r - 4 : G.L + r + 4;
    c->drawCircle(x, y - 12, r, fill(withAlpha(a.col, .18f)));
    c->drawCircle(x, y - 12, r, stroke(a.col, 1.6f));
    for (int k = 0; k < 3; ++k) { const double q = 6.283185307 * (turn + k / 3.); c->drawCircle(x + r * .55f * (float)std::cos(q), y - 12 + r * .55f * (float)std::sin(q), r * .17f, fill(white(.5f))); }
  }
  SkPathBuilder b;  // the older, the wavier
  const float x0 = G.L + r + 4, x1 = G.R - r - 4;
  for (int i = 0; i <= 60; ++i) {
    const float t = (float)i / 60, q = y - 12 + r + 5 * age * std::sin(t * 19) * std::sin(t * 3.1416f), x = x0 + (x1 - x0) * t;
    if (i) b.lineTo(x, q); else b.moveTo(x, q);
  }
  c->drawPath(b.detach(), stroke(kWoolBrown, 5));
  c->drawRRect(cornered(SkRect::MakeXYWH(G.w / 2 - 14, y - 12 + r - 20, 28, 15), 3), fill(white(.4f)));  // the head
}
void part(SkCanvas* c, const PicArgs& a, const Room& G, float swing, double turn) {
  const V v{a.d, a.s};
  switch (kindOf(a.d, a.s)) {
    case 1: return tine(c, a, G, v, swing);
    case 2: return string(c, a, G, v, swing);
    case 3: return tape(c, a, G, v, turn);
    default: return bars(c, a, G, v);
  }
}

void paint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Room G(z);
  const V v{a.d, a.s};
  c->drawRect(SkRect::MakeSize(z), fill(wellGround(0xff16151a)));  // colour: the well's own ground
  if (!a.under || kindOf(a.d, a.s) == 0) part(c, a, G, 0, 0);
  if (a.thumb) return;
  static constexpr const char* kName[4] = {"Drawbars", "Electric piano", "Clav", "Tape"};
  const std::string reel = v.text("reel", "strings");
  std::string say = kName[kindOf(a.d, a.s)];
  if (kindOf(a.d, a.s) == 0) { say += " "; for (const char* k : kBar) say += fmt("%.0f", v(k, 0)); }
  if (kindOf(a.d, a.s) == 1) say += v.text("ep", "tine") == "reed" ? ", reeds" : ", tines";
  if (kindOf(a.d, a.s) == 3) say += ", " + reel;
  text(c, a, say, G.L, 20, white(.62f), 10, 0, true);
  keys(c, a, G, nullptr);
  if (!a.under && v.text("spin", "off") != "off") horn(c, a, G, .12);
}
void move(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Room G(z);
  const V v{a.d, a.s};
  const std::vector<float>& r = a.heard->report;
  float loud = 0;
  for (size_t i = 2; i < r.size(); ++i) loud = std::max(loud, r[i] - std::floor(r[i]));
  if (kindOf(a.d, a.s)) part(c, a, G, 9 * loud * (float)std::sin(a.heard->now * 31), loud > .001f ? a.heard->now * .4 : 0);
  if (!r.empty()) keys(c, a, G, &r);
  if (v.text("spin", "off") != "off") horn(c, a, G, r.empty() ? .12 : r[0]);
}

void handles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Room G(z);
  const V v{d, s};
  const int kind = kindOf(d, s);
  const auto along = [&](const char* k, double def, float x, float y, const char* name, double way, double per) {
    const double was = v(k, def);
    o.push_back(handle(k, x, y, d.color, std::string(name) + " " + pct(was), {k}, [=](DeviceState& q, SkPoint, SkPoint by) { q.v[k] = clampd(std::round(was + way * by.x() * per), 0, 100); }));
  };
  if (kind == 0) for (int i = 0; i < 9; ++i) {
    const char* k = kBar[i];
    const double was = v(k, 0);
    o.push_back(handle(k, G.bx(i), G.by(was) + 5, kCap[i], std::string(kFoot[i]) + ": " + fmt("%.0f", was), {k}, [=](DeviceState& q, SkPoint, SkPoint by) { q.v[k] = clampd(std::round(was + by.y() / G.step()), 0, 8); }));
  }
  const double per = 100 / (G.x(100) - G.x(0));
  if (kind == 1) {
    const float tip = G.x(v("ring", 60)), px = tip + 12 + 34 * (float)(1 - v("bark", 40) / 100);
    along("bell", 40, G.L + 30 + (tip - G.L - 40) * (float)v("bell", 40) / 100, G.mid() - 12, "Bell", 1, 100 / std::max(30.f, tip - G.L - 40));
    along("ring", 60, tip, G.mid() + 12, "Ring", 1, per);
    along("bark", 40, px + 11, G.mid() - 22, "Bark", -1, 100 / 34.);
  }
  if (kind == 2) {
    along("mute", 0, G.x(100 - v("mute", 0)) + 10, G.mid() - 10, "Mute", -1, per);
    const double was = v("bite", 55);
    o.push_back(handle("bite", G.L + 34, G.mid() - 2 - 26 * (float)was / 100 - 8, d.color, "Bite " + pct(was), {"bite"}, [=](DeviceState& q, SkPoint, SkPoint by) { q.v["bite"] = clampd(std::round(was - by.y() / 26 * 100), 0, 100); }));
  }
  if (kind == 3) {
    const double was = v("age", 30);
    o.push_back(handle("age", G.w / 2, G.up(was), d.color, "Age " + pct(was), {"age"}, [=](DeviceState& q, SkPoint, SkPoint by) { q.v["age"] = clampd(std::round(was - by.y() / (G.B - G.T) * 100), 0, 100); }));
  }
}
double tail(const DeviceDef& d, const DeviceState& s) { const int k = kindOf(d, s); return k == 0 ? .2 : V{d, s}("rel", .08) + .3; }
}  // namespace

void addPicsKeys(std::map<std::string, InstPic>& o) {
  InstPic& p = o["keybd"];
  p.width = 300;
  p.paint = paint;
  p.handles = handles;
  p.move = move;
  p.tail = tail;
  p.hear = true;
  p.hearPitch = 60;
}
}  // namespace fn::dev
