// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Looper's picture (30 Dec 2026), a pedal: the loop as a ring of what is on it, its hand, and the button in the
// middle that does the next thing (engine/core/dev_looper.h). Beside it Stop, Undo and Clear; the line at the left is the level.
// What the button does comes from the engine's report, so the picture always tells what the loop does now.
#include <algorithm>
#include <cmath>

#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
enum { Empty, Waiting, Recording, Playing, Over, Stopped };
constexpr int kBins = 48;
constexpr SkColor kRec = 0xffff5a4f;  // colour: a recording light

struct Pedal {
  float cx, cy, in = 38, out = 66, L = 16, T = 40, B;
  SkRect key[3];
  double lev;
  Pedal(const DeviceDef& d, const DeviceState& s, SkSize z) {
    V v{d, s};
    lev = v("lev", 0);
    B = z.height() - 26;
    cx = 106;
    cy = z.height() / 2 + 10;
    for (int i = 0; i < 3; ++i) key[i] = SkRect::MakeXYWH(z.width() - 58, 52 + 40 * (float)i, 48, 30);
  }
  float y(double db) const { return B - (B - T) * (float)clampd((db + 60) / 72, 0, 1); }
  double db(float py) const { return clampd(std::round(((B - py) / (B - T) * 72 - 60) * 10) / 10, -60, 12); }
  bool middle(SkPoint p) const { return SkPoint::Distance(p, {cx, cy}) < in - 4; }
};
constexpr const char* kKey[3] = {"halt", "undo", "wipe"};
constexpr const char* kName[3] = {"Stop", "Undo", "Clear"};

// a press: any change to a number above 0 (dev_looper.h)
void press(DeviceState& s, const char* k) { double& v = s.v[k]; v = v >= 1 ? .5 : 1; }

void light(SkCanvas* c, const PicArgs& a, const Pedal& P, int st, bool waits) {  // the middle: what a press does
  const SkColor col = st == Recording || st == Over ? kRec : st == Playing ? a.col : white(.85f);
  c->drawCircle(P.cx, P.cy, P.in - 5, fill(withAlpha(col, st == Recording || st == Over ? .3f : .14f)));
  c->drawCircle(P.cx, P.cy, P.in - 5, stroke(withAlpha(col, waits ? .5f : 1), 2, waits, 4, 4));
  const float x = P.cx, y = P.cy - 6;
  const bool on = st == Playing, play = st == Recording || st == Over || st == Stopped;
  if (on) {  // a plus: on top
    c->drawLine(x - 8, y, x + 8, y, stroke(kRec, 3));
    c->drawLine(x, y - 8, x, y + 8, stroke(kRec, 3));
  } else if (play) {
    SkPathBuilder b;
    b.moveTo(x - 6, y - 8).lineTo(x + 9, y).lineTo(x - 6, y + 8).close();
    c->drawPath(b.detach(), fill(SK_ColorWHITE));
  } else c->drawCircle(x, y, 7.5f, fill(kRec));
  text(c, a, st == Waiting ? "Waits" : st == Recording ? "Close" : st == Playing ? "On Top" : st == Over ? "Play" : st == Stopped ? "Play" : "Record", x, P.cy + 18, white(.85f), 9.5f, 1, true);
}
void ring(SkCanvas* c, const PicArgs& a, const Pedal& P, const std::vector<float>* r) {
  const int st = r ? (int)(*r)[0] : Empty;
  const SkColor col = st == Recording || st == Over ? kRec : a.col;
  const float pos = r ? (*r)[1] : 0;
  for (int i = 0; i < kBins; ++i) {
    const double q = 6.283185307 * (i + .5) / kBins, h = r && (*r)[2] > 0 ? 2 + (P.out - P.in - 2) * litOf((*r)[7 + (size_t)i]) : 2;
    const float s = (float)std::sin(q), k = (float)-std::cos(q);
    const bool gone = r && (i + .5f) / kBins <= pos;
    c->drawLine(P.cx + P.in * s, P.cy + P.in * k, P.cx + (P.in + (float)h) * s, P.cy + (P.in + (float)h) * k, stroke(r && (*r)[2] > 0 ? withAlpha(col, st == Stopped ? .35f : gone ? 1 : .5f) : white(.18f), 3));
  }
  if (st == Playing || st == Over) {
    const double q = 6.283185307 * pos;
    const float s = (float)std::sin(q), k = (float)-std::cos(q);
    c->drawLine(P.cx + (P.in - 2) * s, P.cy + (P.in - 2) * k, P.cx + (P.out + 2) * s, P.cy + (P.out + 2) * k, stroke(SK_ColorWHITE, 1.5f));
  }
}

void looperPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Pedal P(a.d, a.s, z);
  V v{a.d, a.s};
  const std::string sync = v.text("sync", "bar"), speed = v.text("speed", "one");
  std::string says = sync == "now" ? "Starts at once" : sync == "beat" ? "Starts on beat" : "Starts on bar";
  if (speed != "one") says += speed == "half" ? ", half speed" : ", double speed";
  if (v.text("rev", "") == "1") says += ", backwards";
  text(c, a, says, 12, 14, white(.5f), 9, 0);
  vline(c, P.L, P.T, P.B, stroke(white(.16f), 2));
  vline(c, P.L, P.y(P.lev), P.B, stroke(a.col, 2));
  text(c, a, P.lev <= -59.9 ? "off" : fmt("%.1f", P.lev), P.L, P.B + 13, white(.45f), 8.5f, 1);
  for (int i = 0; i < 3; ++i) {
    c->drawRRect(cornered(P.key[i], 5), fill(white(.07f)));
    text(c, a, kName[i], P.key[i].centerX(), P.key[i].centerY() + 3.5f, white(.75f), 9.5f, 1, true);
  }
  if (a.under) return;
  ring(c, a, P, nullptr);
  light(c, a, P, Empty, false);
}
bool looperTold(const std::vector<float>& r) { return r.size() >= 7 + kBins && r[0] > .5f; }
void looperMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Pedal P(a.d, a.s, z);
  const std::vector<float>& r = a.heard->report;
  if (r.size() < 7 + kBins) return;
  ring(c, a, P, &r);
  light(c, a, P, (int)r[0], r[4] > .5f);
  if (r[2] > 0) text(c, a, r[5] >= 1 ? fmt(std::fabs(r[5] - std::round(r[5])) < .01 ? "%.0f beats" : "%.1f beats", r[5]) : fmt("%.1f s", r[2]), P.cx, z.height() - 8, white(.5f), 9, 1);
  if (r[3] > .5f) c->drawRRect(cornered(P.key[1], 5), stroke(kAmber, 1.5f));  // the last layer is taken back
}

void looperHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Pedal P(d, s, z);
  o.push_back(handle("lev", P.L, P.y(P.lev), d.color, P.lev <= -59.9 ? std::string("Loop off") : fmt("Loop %.1f dB", P.lev), {"lev"}, [P](DeviceState& s, SkPoint p, SkPoint) { s.v["lev"] = P.db(p.y()); }));
}
bool looperTap(const DeviceDef& d, DeviceState& s, SkSize z, SkPoint p, std::vector<std::string>& keys) {
  const Pedal P(d, s, z);
  if (P.middle(p)) { press(s, "go"); keys.push_back("go"); return true; }
  for (int i = 0; i < 3; ++i) if (P.key[i].contains(p.x(), p.y())) { press(s, kKey[i]); keys.push_back(kKey[i]); return true; }
  return false;
}
const char* looperSays(const DeviceState& s, SkSize z, SkPoint p) {
  static const DeviceDef none;
  const Pedal P(none, s, z);
  if (P.middle(p)) return "Record, then play, then record on top";
  static const char* const kSays[3] = {"Stop, or play again from the start", "Take the last layer away, or bring it back", "Empty the loop"};
  for (int i = 0; i < 3; ++i) if (P.key[i].contains(p.x(), p.y())) return kSays[i];
  return nullptr;
}
}  // namespace

void looperPics(std::map<std::string, InstPic>& o) {
  InstPic p{250, looperPaint, looperHandles};
  p.tap = looperTap;
  p.says = looperSays;
  p.move = looperMove;
  p.told = looperTold;
  o["loopr"] = p;
}
}  // namespace fn::dev
