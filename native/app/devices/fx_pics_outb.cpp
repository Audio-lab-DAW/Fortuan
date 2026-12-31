// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Outboard's picture (30 Dec 2026): the way of the sound, from the song out to the hardware and back. The two lines
// are how much goes out and how much comes back, with what they carry now; between them the box and how long the way takes.
#include <algorithm>
#include <cmath>

#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
struct Way {
  float L = 26, R, T = 44, B, x0, x1, y0, y1;
  double send, ret;
  bool out, in, synth;
  Way(const DeviceDef& d, const DeviceState& s, SkSize z) {
    V v{d, s};
    send = v("send", 0);
    ret = v("ret", 0);
    synth = d.inst;
    out = v.text(synth ? "port" : "out", "off") != "off";
    in = v.text("in", "off") != "off";
    R = z.width() - 26;
    B = z.height() - 30;
    x0 = z.width() / 2 - 42;
    x1 = z.width() / 2 + 42;
    y0 = (T + B) / 2 - 27;
    y1 = (T + B) / 2 + 27;
  }
  float y(double db, double top) const { return B - (B - T) * (float)clampd((db + 60) / (top + 60), 0, 1); }
  double db(float py, double top) const { return clampd(std::round(((B - py) / (B - T) * (top + 60) - 60) * 10) / 10, -60, top); }
};
std::string named(const std::string& k) {  // "p2" -> "3 + 4", "m1" -> "1"
  if (k.size() < 2) return "";
  const int n = std::atoi(k.c_str() + 1);
  return k[0] == 'p' ? std::to_string(2 * n - 1) + " + " + std::to_string(2 * n) : std::to_string(n);
}
void arrow(SkCanvas* c, float a, float b, float y, SkColor col, bool there) {
  c->drawLine(a, y, b - (there ? 7 : 0), y, stroke(col, 2, !there, 3, 4));
  if (!there) return;
  SkPathBuilder p;
  p.moveTo(b - 8, y - 5).lineTo(b, y).lineTo(b - 8, y + 5).close();
  c->drawPath(p.detach(), fill(col));
}

void outboardPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Way W(a.d, a.s, z);
  V v{a.d, a.s};
  const float m = (W.T + W.B) / 2;
  text(c, a, W.synth ? (W.out ? "Notes, channel " + fmt("%.0f", v("ch", 1)) : "No MIDI output") : W.out ? "Out " + named(v.text("out", "")) : "No output", W.L - 12, 18, white(W.out ? .75f : .45f), 10, 0, W.out);
  text(c, a, W.in ? "In " + named(v.text("in", "")) : "No input", W.R + 12, 18, white(W.in ? .75f : .45f), 10, 2, W.in);
  for (int i = W.synth ? 1 : 0; i < 2; ++i) {
    const float x = i ? W.R : W.L, y = i ? W.y(W.ret, 24) : W.y(W.send, 12);
    const bool there = i ? W.in : W.out;
    const double db = i ? W.ret : W.send;
    vline(c, x, W.T, W.B, stroke(white(.16f), 2));
    vline(c, x, y, W.B, stroke(there ? a.col : white(.3f), 2));
    text(c, a, db <= -59.9 ? "off" : fmt("%.1f", db), x, W.B + 14, white(.45f), 8.5f, 1);
  }
  arrow(c, W.L + 14, W.x0 - 4, m, W.out ? a.col : white(.25f), W.out);
  arrow(c, W.x1 + 4, W.R - 14, m, W.in ? a.col : white(.25f), W.in);
  const SkRect box = SkRect::MakeLTRB(W.x0, W.y0, W.x1, W.y1);
  c->drawRRect(cornered(box, 4), fill(white(.07f)));
  c->drawRRect(cornered(box, 4), stroke(white(.4f), 1.5f));
  if (W.synth) {  // a row of keys
    const float w = (W.x1 - W.x0 - 20) / 7;
    for (int i = 0; i < 7; ++i) c->drawRect(SkRect::MakeXYWH(W.x0 + 10 + w * (float)i, W.y0 + 9, w - 1.5f, 17), fill(white(.6f)));
    for (int i : {0, 1, 3, 4, 5}) c->drawRect(SkRect::MakeXYWH(W.x0 + 10 + w * (float)i + w * .66f, W.y0 + 9, w * .6f, 10), fill(SkColorSetRGB(24, 26, 32)));  // colour: a black key
  } else for (int i = 0; i < 3; ++i) {  // three knobs: a piece of gear
    const float x = W.x0 + 20 + 22 * (float)i, y = W.y0 + 17;
    c->drawCircle(x, y, 7, stroke(white(.55f), 1.5f));
    const float q = -.9f + .8f * (float)i;
    c->drawLine(x, y, x + 6 * std::sin(q), y - 6 * std::cos(q), stroke(white(.75f), 1.5f));
  }
  const double ms = v("delay", 0);
  text(c, a, W.in && W.out ? (ms > 0 ? fmt("%.1f ms", ms) : std::string("Not measured")) : W.out ? (W.synth ? "Notes only" : "Send only") : W.in ? "Synth in" : "Not connected", (W.x0 + W.x1) / 2, W.y1 - 9, white(.75f), 9.5f, 1, true);
}
bool outboardTold(const std::vector<float>& r) { return r.size() >= 3 && (r[1] > kQuiet || r[2] > kQuiet || ((int)r[0] & 4)); }
void outboardMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Way W(a.d, a.s, z);
  const std::vector<float>& r = a.heard->report;
  if (r.size() < 3) return;
  const auto& f = falling(a, {{dbOf(r[1]), 26}, {dbOf(r[2]), 26}});
  if (W.synth && W.out && r[1] > 0) c->drawCircle(W.L + 4, (W.T + W.B) / 2, 4 + 5 * r[1], fill(a.col));  // a key is down
  if (!W.synth && W.out) liveBar(c, W.L + 6, W.B, W.y(f[0], 12), SK_ColorWHITE);
  if (W.in) liveBar(c, W.R - 9, W.B, W.y(f[1], 24), SK_ColorWHITE);
  if ((int)r[0] & 4) c->drawRRect(cornered(SkRect::MakeLTRB(W.x0, W.y0, W.x1, W.y1), 4), stroke(kAmber, 1.5f));  // its chirps are on their way
}
void outboardHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Way W(d, s, z);
  if (!W.synth) o.push_back(handle("send", W.L, W.y(W.send, 12), d.color, W.send <= -59.9 ? std::string("Send off") : fmt("Send %.1f dB", W.send), {"send"}, [W](DeviceState& s, SkPoint p, SkPoint) { s.v["send"] = W.db(p.y(), 12); }));
  o.push_back(handle("ret", W.R, W.y(W.ret, 24), d.color, W.ret <= -59.9 ? std::string("Return off") : fmt("Return %.1f dB", W.ret), {"ret"}, [W](DeviceState& s, SkPoint p, SkPoint) { s.v["ret"] = W.db(p.y(), 24); }));
}
}  // namespace

void outboardPics(std::map<std::string, InstPic>& o) {
  InstPic p{250, outboardPaint, outboardHandles};
  p.move = outboardMove;
  p.told = outboardTold;
  o["outbd"] = p;
}
void addPicsOutboard(std::map<std::string, InstPic>& o) {
  outboardPics(o);
  o["outbi"] = o["outbd"];
  o.erase("outbd");
}
}  // namespace fn::dev
