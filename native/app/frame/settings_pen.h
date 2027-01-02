// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The pen the small pictures of the Settings pages are drawn with (settings_pics.cpp: one per switch and choice;
// settings_icons.cpp: one per row that has no such picture), and the small things many of them share.
#pragma once
#include <cmath>
#include <functional>
#include <initializer_list>
#include <string>

#include "core/safe_text.h"
#include "core/ui/flat.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace fn::frame::pics {
using namespace ui;

inline constexpr SkColor kOrange = 0xffff9d3c, kTrack = 0xff4f8dff, kGreen = 0xff35c48d, kViolet = 0xffb583ff;  // colour: the tracks and clips of the small pictures, the same in every theme as clip colours are

// the pen box of one picture: the middle of its rectangle, and inks that dim as a whole when the tile is not lit
struct P {
  SkCanvas* c;
  const Ctx& x;
  const Theme& t;
  float cx, cy;
  bool lit;
  SkColor hi, lo, face, acc, ok, unit, rec, org, trk, dsp;
  P(SkCanvas* cv, const Ctx& cx_, const SkRect& r, bool l) : c(cv), x(cx_), t(cx_.th), cx(r.centerX()), cy(r.centerY()), lit(l) {
    const float a = lit ? 1.f : 0.5f;
    hi = withAlpha(t.ink, a);
    lo = withAlpha(t.mut, lit ? 0.8f : 0.45f);
    face = withAlpha(mix(t.ink, t.panel2, 0.22f), lit ? 1.f : 0.7f);
    acc = withAlpha(t.accent, a);
    ok = withAlpha(t.ok, a);
    unit = withAlpha(t.unit, a);
    rec = withAlpha(t.rec, a);
    org = withAlpha(kOrange, a);
    trk = withAlpha(kTrack, a);
    dsp = t.display;
  }
  SkColor dim(SkColor col, float k = 0.5f) const { return withAlpha(col, k * (lit ? 1.f : 0.5f)); }
  static SkPaint ink(SkColor col) { SkPaint p; p.setAntiAlias(true); p.setColor(col); return p; }
  static SkPaint pen(SkColor col, float w) {
    SkPaint p = ink(col);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(w);
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeJoin(SkPaint::kRound_Join);
    return p;
  }
  // everything below is in points from the middle of the picture
  void box(float X, float Y, float W, float H, SkColor col, float rad = 1.5f) const {
    if (W > 0 && H > 0) c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(cx + X, cy + Y, W, H), rad, rad), ink(col));
  }
  void frame(float X, float Y, float W, float H, SkColor col, float rad = 2, float w = 1.3f) const {
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(cx + X, cy + Y, W, H), rad, rad), pen(col, w));
  }
  void line(float x0, float y0, float x1, float y1, SkColor col, float w = 1.4f) const { c->drawLine(cx + x0, cy + y0, cx + x1, cy + y1, pen(col, w)); }
  void dot(float X, float Y, float rad, SkColor col) const { c->drawCircle(cx + X, cy + Y, rad, ink(col)); }
  void ring(float X, float Y, float rad, SkColor col, float w = 1.4f) const { c->drawCircle(cx + X, cy + Y, rad, pen(col, w)); }
  void arc(float X, float Y, float rad, float from, float sweep, SkColor col, float w = 1.4f) const {
    c->drawArc(SkRect::MakeLTRB(cx + X - rad, cy + Y - rad, cx + X + rad, cy + Y + rad), from, sweep, false, pen(col, w));
  }
  void poly(std::initializer_list<SkPoint> pts, SkColor col, float w = 1.4f, bool fill = false, bool close = false) const {
    SkPathBuilder b;
    bool first = true;
    for (auto& q : pts) { if (first) b.moveTo(cx + q.x(), cy + q.y()); else b.lineTo(cx + q.x(), cy + q.y()); first = false; }
    if (close || fill) b.close();
    c->drawPath(b.detach(), fill ? ink(col) : pen(col, w));
  }
  void arrow(float x0, float y0, float x1, float y1, SkColor col, float head = 3.2f, float w = 1.4f) const {
    line(x0, y0, x1, y1, col, w);
    const float a = std::atan2(y1 - y0, x1 - x0);
    for (float d : {2.5f, -2.5f}) line(x1, y1, x1 + std::cos(a + d) * head, y1 + std::sin(a + d) * head, col, w);
  }
  // text with its middle at X, its baseline at Y
  void text(const std::string& s, float X, float Y, float size, SkColor col, bool bold = false, float maxW = 70) const {
    SkFont f = x.text.ui();
    f.setSize(size);
    if (bold) f.setEmbolden(true);
    float w = utf8::width(f, s);
    if (w > maxW && w > 0) { f.setSize(std::max(6.f, size * maxW / w - 0.05f)); w = utf8::width(f, s); }
    utf8::draw(c, s, cx + X - w / 2, cy + Y, f, ink(col));
  }
  // a number as the picture: big, with its unit small under it
  void num(const std::string& big, const std::string& small = "") const {
    const bool unit = !small.empty() && small.size() <= 6;  // words under a number are too small to read here, and the control says them
    text(big, 0, unit ? 2 : 5.5f, 15, hi, true, 48);
    if (unit) text(small, 0, 12.5f, 8.5f, lo);
  }
  // a wave from x0 to x1 around Y
  void wave(float x0, float x1, float Y, float amp, float cycles, SkColor col, float w = 1.5f, float phase = 0) const {
    SkPathBuilder b;
    for (int i = 0; i <= 28; ++i) {
      const float k = i / 28.f, px = cx + x0 + (x1 - x0) * k, py = cy + Y - std::sin(phase + k * cycles * 6.2832f) * amp;
      if (i) b.lineTo(px, py); else b.moveTo(px, py);
    }
    c->drawPath(b.detach(), pen(col, w));
  }
  void bars(float x0, float Y, int n, float step, float bw, SkColor col, float amp = 10, float seed = 0) const {  // wave bars around Y
    for (int i = 0; i < n; ++i) { const float h = 2 + amp * std::fabs(std::sin(i * 1.7f + seed)); box(x0 + i * step, Y - h / 2, bw, h, col, bw / 2); }
  }
  // ---- small things many pictures share
  void win(float W = 40, float H = 26) const { box(-W / 2, -H / 2, W, H, face, 3); box(-W / 2, -H / 2, W, 4.5f, dim(lo, 0.6f), 2); }
  void sheet(float X, float Y, float W = 15, float H = 20, SkColor col = 0) const {  // a file: a page with a folded corner
    const SkColor k = col ? col : face;
    poly({{X, Y}, {X + W - 5, Y}, {X + W, Y + 5}, {X + W, Y + H}, {X, Y + H}}, k, 1, true);
    poly({{X + W - 5, Y}, {X + W - 5, Y + 5}, {X + W, Y + 5}}, dim(lo, 0.9f), 1, true);
  }
  void folder(float X, float Y, float W = 24, float H = 17, SkColor col = 0) const {
    const SkColor k = col ? col : face;
    box(X, Y, W * 0.45f, 5, k, 1.5f);
    box(X, Y + 3, W, H - 3, k, 2);
  }
  void clock(float X, float Y, float rad, SkColor col) const { ring(X, Y, rad, col); line(X, Y, X, Y - rad * 0.6f, col); line(X, Y, X + rad * 0.5f, Y + rad * 0.15f, col); }
  void turn(float X, float Y, float rad, SkColor col, float w = 1.5f) const {  // an arrow that goes round
    arc(X, Y, rad, -60, 290, col, w);
    const float a = -60 * 3.14159265f / 180, px = X + std::cos(a) * rad, py = Y + std::sin(a) * rad;
    poly({{px - 3.6f, py - 2.2f}, {px + 0.6f, py + 0.4f}, {px + 1.4f, py - 4.4f}}, col, w);
  }
  void pointer(float X, float Y, SkColor col) const { poly({{X, Y}, {X, Y + 10}, {X + 2.8f, Y + 7.4f}, {X + 5, Y + 11.6f}, {X + 6.6f, Y + 10.8f}, {X + 4.5f, Y + 6.8f}, {X + 7.6f, Y + 6.6f}}, col, 1, true); }
  void check(float X, float Y, float s, SkColor col, float w = 1.8f) const { poly({{X - s, Y}, {X - s * 0.3f, Y + s * 0.7f}, {X + s, Y - s * 0.7f}}, col, w); }
  void cross(float X, float Y, float s, SkColor col, float w = 1.6f) const { line(X - s, Y - s, X + s, Y + s, col, w); line(X - s, Y + s, X + s, Y - s, col, w); }
  void speaker(float X, float Y, float s, SkColor col) const {
    poly({{X, Y - s * 0.25f}, {X + s * 0.3f, Y - s * 0.25f}, {X + s * 0.65f, Y - s * 0.55f}, {X + s * 0.65f, Y + s * 0.55f}, {X + s * 0.3f, Y + s * 0.25f}, {X, Y + s * 0.25f}}, col, 1, true);
  }
  void phones(float X, float Y, float s, SkColor col) const {  // headphones
    arc(X, Y, s, 180, 180, col, 1.6f);
    box(X - s - 1.5f, Y - 1, 4, s * 0.8f, col, 1.5f);
    box(X + s - 2.5f, Y - 1, 4, s * 0.8f, col, 1.5f);
  }
  void mic(float X, float Y, float s, SkColor col) const {
    box(X - s * 0.28f, Y - s, s * 0.56f, s * 1.15f, col, s * 0.28f);
    arc(X, Y - s * 0.2f, s * 0.55f, 0, 180, col, 1.4f);
    line(X, Y + s * 0.35f, X, Y + s * 0.8f, col);
    line(X - s * 0.35f, Y + s * 0.8f, X + s * 0.35f, Y + s * 0.8f, col);
  }
  void metro(float X, float Y, SkColor col, SkColor arm) const {  // a metronome
    poly({{X - 3.5f, Y - 10}, {X + 3.5f, Y - 10}, {X + 7.5f, Y + 10}, {X - 7.5f, Y + 10}}, col, 1, true);
    line(X, Y + 5, X + 5.5f, Y - 8, arm, 1.5f);
    dot(X + 3.6f, Y - 3.5f, 1.8f, arm);
  }
  void rows(float X, float Y, float W, int n, float rowH, float gap = 2, bool heads = true) const {  // a few tracks with clips
    static const SkColor cols[5] = {kTrack, kOrange, kGreen, kViolet, 0xffff6b6b};  // colour: as above
    static const float at[5][2] = {{0.0f, 0.62f}, {0.2f, 0.7f}, {0.08f, 0.45f}, {0.4f, 0.55f}, {0.0f, 0.8f}};
    for (int i = 0; i < n; ++i) {
      const float y = Y + i * (rowH + gap), x0 = X + (heads ? 6 : 0), w = W - (heads ? 6 : 0);
      if (heads) box(X, y, 4.5f, rowH, dim(lo, 0.8f), 1);
      box(x0 + w * at[i % 5][0], y, w * at[i % 5][1], rowH, dim(cols[i % 5], 0.85f), 1.5f);
    }
  }
  void playhead(float X, float y0, float y1, SkColor col, float w = 1.5f) const { line(X, y0, X, y1, col, w); }
  void moon(float X, float Y, float s, SkColor col) const {
    SkPathBuilder b;
    b.addCircle(cx + X, cy + Y, s);
    SkPathBuilder cut;
    cut.addCircle(cx + X + s * 0.5f, cy + Y - s * 0.3f, s * 0.85f);
    c->save();
    c->clipPath(cut.detach(), SkClipOp::kDifference, true);
    c->drawPath(b.detach(), ink(col));
    c->restore();
  }
  void sun(float X, float Y, float s, SkColor col) const {
    dot(X, Y, s * 0.5f, col);
    for (int i = 0; i < 8; ++i) { const float a = i * 0.7854f; line(X + std::cos(a) * s * 0.75f, Y + std::sin(a) * s * 0.75f, X + std::cos(a) * s, Y + std::sin(a) * s, col, 1.3f); }
  }
  void key(float X, float Y, float W, float H, SkColor col) const { box(X, Y, W, H, dim(col, 0.35f), 2.5f); box(X + 1, Y + 0.5f, W - 2, H - 3, col, 2); }
  void pads(float X, float Y, int nx, int ny, float s, float gap, const std::function<SkColor(int, int)>& col) const {
    for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) box(X + i * (s + gap), Y + j * (s + gap), s, s, col(i, j), 1.5f);
  }
  void noise(float x0, float x1, float Y, float ampL, float ampR, SkColor col) const {  // a noisy line, louder on one side
    SkPathBuilder b;
    for (int i = 0; i <= 22; ++i) {
      const float k = i / 22.f, a = ampL + (ampR - ampL) * k, v = std::sin(i * 12.9898f) * 43758.5453f, f = (v - std::floor(v)) * 2 - 1;
      if (i) b.lineTo(cx + x0 + (x1 - x0) * k, cy + Y + f * a); else b.moveTo(cx + x0, cy + Y + f * a);
    }
    c->drawPath(b.detach(), pen(col, 1.2f));
  }
  void magnifier(float X, float Y, float s, SkColor col) const { ring(X, Y, s, col, 1.6f); line(X + s * 0.75f, Y + s * 0.75f, X + s * 1.7f, Y + s * 1.7f, col, 2); }
};

// A picture that is off is drawn with full inks and then dimmed as one: dimmed shape by shape, an arrow's point and every
// other crossing would be brighter than the rest
template <class F> void drawDimmable(SkCanvas* c, const SkRect& r, bool lit, F draw) {
  if (lit) return draw(true);
  const SkRect around = r.makeOutset(2, 3);
  c->saveLayerAlphaf(&around, 0.5f);
  draw(true);
  c->restore();
}

}  // namespace fn::frame::pics
