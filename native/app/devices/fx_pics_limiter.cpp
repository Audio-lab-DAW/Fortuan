// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the pictures of the Limiter's mode Master and of the Simple Limiter (28 Dec 2026).
//
// The Limiter, from top to bottom: boxes for what is shown and for the sections; the sections; the song from start to end with
// what the limiter takes off its top, its loudness as a white line to pull, and marks where it is too loud; the wall (the last
// seconds of sound); the bar that says which stage did most of the work; Learn, the four artifacts at their worst place, Fix.
// Cool is the song, warm is what is taken: dark orange the slow stage (Level), orange the clipped tips of hits (Tips), cream
// the fast stage (Peaks). What it knows of the song stands in limiter_song.h.
//
// The Simple Limiter has the wall alone: one colour for all it takes, and no bar. In the wall the white line is the ceiling and
// the dot pushes the sound against it.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/ui/menu_icons.h"
#include "devices/inst_pics_kit.h"
#include "devices/limiter_song.h"
#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr double kSecs = 6, kLo = -36, kHi = 9;
constexpr SkColor kSound = 0xff2f8cc4, kSnap = 0xffffe26b, kOnWarm = 0xff1a1408;  // colour: the sound cool, what is taken warm, in every theme (the picture is always dark)
constexpr float kFoot = 14, kWide = 480;
constexpr SkColor kBands[3] = {0xff3f51b5, 0xff2f8cc4, 0xff5cc8c0}, kBad = 0xffe5483d, kNearly = 0xffffcf5a, kGood = 0xff2e9e5b, kBox = 0xff26282d, kLit = 0xff2b62b8;  // colour: bass, middle and highs
constexpr SkColor kStage[2][3] = {{0xffb24a17, 0xffff9a3d, 0xffffe0b2}, {0xff8f5bd6, 0xffff9a3d, 0xffffe26b}};  // colour: the three stages, warm or one each
constexpr SkColor kMapGround = 0xff0d0e10, kOnWhite = 0xff111318, kGreySong = 0xff6a6e78, kQuietBlue = 0xff24407a;  // colour: the picture is dark in every theme
constexpr double kMapLo = -34, kMapHi = -4;

// where everything stands, from top to bottom
struct Rows {
  float L = 8, R, headB = 24, secT = 28, secB = 42, mapT, mapB, wallT, wallB, barT, barB, footT, footB;
  explicit Rows(SkSize z) : R(z.width() - 8) {
    const lims::Look& k = lims::look();
    footB = z.height() - 4; footT = footB - 24; barB = footT - 4; barT = barB - kFoot;
    mapT = secB;
    wallB = barT - 2;
    const float room = wallB - mapT;
    mapB = k.map ? k.wall ? mapT + room * .52f : wallB : mapT;
    wallT = k.map ? mapB + 4 : mapT + 2;
  }
  float x(double f) const { return L + (R - L) * (float)f; }
  double f(float px) const { return clampd((px - L) / (R - L), 0, 1); }
  float my(double db) const { return mapB - (mapB - mapT - 4) * (float)clampd((db - kMapLo) / (kMapHi - kMapLo), 0, 1); }
};
struct Btn { const char *id, *word, *glyph, *tip; SkRect r; bool on; };
std::vector<Btn> buttons(const lims::Song& S, SkSize z) {
  const Rows W(z);
  const lims::Look& k = lims::look();
  std::vector<Btn> o;
  float x = W.L;
  auto left = [&](const char* id, const char* word, const char* g, float w, bool on, const char* tip) { o.push_back({id, word, g, tip, SkRect::MakeXYWH(x, 6, w, 18), on}); x += w + 3; };
  left("looks", "Colours", "drop", 70, false, "Choose colours of song and Limiter");
  left("map", "Map", "overview", 50, k.map, "Show whole song");
  left("wall", "Wall", "wave", 50, k.wall, "Show last seconds");
  left("marks", "Marks", "info", 56, k.marks, "Yellow and red marks where it is too loud");
  x = W.R - 11;  // the buttons for picture and dials reach over the corner
  auto right = [&](const char* id, const char* word, const char* g, float w, bool on, const char* tip) { x -= w; o.push_back({id, word, g, tip, SkRect::MakeXYWH(x, 6, w, 18), on}); x -= 3; };
  right("per", "Per section", "columns", 86, S.per, S.per ? "One setting for whole song. Section settings are kept" : "Different settings for each section of song");
  if (const lims::Sec* c = S.chosen()) {
    right("copy", S.copying ? "Done" : "Copy", "copy", 56, S.copying, S.copying ? "Stop copying" : "Give its settings to other sections: click them");
    right("off", c->off ? "Off" : "On", "power", 46, !c->off, c->off ? "Limit this section again" : "Leave this section alone");
  }
  o.push_back({"learn", S.busy ? "Learning" : "Learn", "find", "Listens to whole song and sets Loudness as high as it stays clean", SkRect::MakeXYWH(W.L, W.footT + 3, 66, 20), S.busy});
  o.push_back({"fix", "Fix", "wand", "Turns down only worst place, just far enough", SkRect::MakeXYWH(W.R - 46, W.footT + 3, 46, 20), false});
  return o;
}
const char* const kArtifact[4] = {"Transients", "Low end", "Distortion", "Pumping"};
SkRect meter(const Rows& W, int i) { const float a = W.L + 74, w = (W.R - 54 - a) / 4; return SkRect::MakeXYWH(a + w * (float)i, W.footT + 2, w - 8, 22); }
int sectionAt(const lims::Song& S, const Rows& W, float px) { for (size_t i = 0; i < S.secs.size(); ++i) if (px >= W.x(S.secs[i].a) && px < W.x(S.secs[i].b)) return (int)i; return -1; }
int edgeAt(const lims::Song& S, const Rows& W, SkPoint p) {  // the section whose end is there
  if (p.y() < W.secT || p.y() > W.secB) return -1;
  for (size_t i = 0; i < S.secs.size(); ++i) if (S.secs[i].b < .9995 && std::fabs(p.x() - W.x(S.secs[i].b)) < 4) return (int)i;
  return -1;
}
double shownLoud(const lims::Song& S) { const lims::Sec* c = S.chosen(); return c ? c->lufs : S.map.ok ? S.map.lufs : -120; }
bool onLoud(const lims::Song& S, const Rows& W, SkPoint p) {
  if (!lims::look().map || shownLoud(S) < -100 || p.y() < W.mapT || p.y() > W.mapB) return false;
  const lims::Sec* c = S.chosen();
  if (S.per && !c) return false;  // each section has its line then, and none is taken
  return std::fabs(p.y() - W.my(shownLoud(S))) < 5 && (!c || (p.x() >= W.x(c->a) && p.x() <= W.x(c->b)));
}

struct LimWall {
  float L, R, T, B;
  double gain, ceil;
  std::string alg;
  bool one;  // the Simple Limiter: one gain, so no stages
  LimWall(const V& v, SkSize z) : L(8), R(z.width() - 8), T(v.d.type == "slim" ? 26 : Rows(z).wallT), B(v.d.type == "slim" ? z.height() - 8 : Rows(z).wallB), gain(v("gain", 0)), ceil(v("ceil", -1)), alg(v.text("alg", "own")), one(v.d.type == "slim") {}
  bool shown() const { return one || lims::look().wall; }
  float y(double db) const { return B - (B - T) * (float)clampd((db - kLo) / (kHi - kLo), 0, 1); }
  double db(float py) const { return kLo + clampd((B - py) / (B - T), 0, 1) * (kHi - kLo); }
  bool character() const { return alg == "velvet" || alg == "glass" || alg == "ember" || alg == "flint"; }
  static constexpr double kQuietSound = -20;  // the dot: where a sound at -20 dB gets to
};

struct LimPast {
  struct At { double t; float out, cut[3]; };  // the peak that came out, and what the stages took, all dB
  std::vector<At> v;  // the oldest first
};

void drawBtn(SkCanvas* c, const PicArgs& a, const Btn& b) {
  c->drawRect(b.r, fill(b.on ? kLit : kBox));
  const SkColor ink = b.on ? SK_ColorWHITE : white(.78f);
  ui::drawGlyph(c, ui::glyphNamed(b.glyph), {b.r.left() + 10, b.r.centerY()}, ink, 11);
  text(c, a, b.word, b.r.left() + 19, b.r.centerY() + 3.6f, ink, 10);
  if (!std::strcmp(b.id, "learn")) {  // a button that sets a dial has a small corner (Ilja's pick KS8, 30 Dec 2026)
    SkPathBuilder p;
    p.moveTo(b.r.right() - 6, b.r.top()); p.lineTo(b.r.right(), b.r.top()); p.lineTo(b.r.right(), b.r.top() + 6); p.close();
    c->drawPath(p.detach(), fill(ink));
  }
}
SkColor songColour(const lims::Song& S, int col, int band) {
  const lims::Look& k = lims::look();
  const double f = (col + .5) / song::lim::kCols;
  if (k.colours == 1) { const double t = clampd((dbOf(S.map.ok ? S.map.out[(size_t)col] : S.in->peak[(size_t)col]) + 24) / 24, 0, 1); return ui::mix(kQuietBlue, kBands[2], (float)t); }
  if (k.colours == 2) {
    float v = 0;
    const int q = std::min(song::lim::kSlices - 1, (int)(f * song::lim::kSlices));
    if (S.map.ok) for (int i = 0; i < 4; ++i) v = std::max(v, song::lim::hurt(i, S.map.raw[(size_t)i][(size_t)q]));
    return v >= 1.6f ? kBad : v >= 1 ? kNearly : kGood;
  }
  if (k.colours == 3) { for (auto& s : S.secs) if (f >= s.a && f < s.b) return s.col; return kBands[1]; }
  return k.colours == 4 ? kGreySong : kBands[band];
}
void drawSong(SkCanvas* c, const PicArgs& a, const lims::Song& S, const Rows& W) {
  c->drawRect(SkRect::MakeLTRB(W.L, W.mapT, W.R, W.mapB), fill(kMapGround));
  if (!S.in) {
    text(c, a, S.busy ? "Listening to song\xE2\x80\xA6" : "Click to see whole song here", (W.L + W.R) / 2, (W.mapT + W.mapB) / 2 + 4, white(.7f), 11, 1);
    return;
  }
  const int n = song::lim::kCols;
  const float w = (W.R - W.L) / (float)n;
  const auto& stage = kStage[lims::look().each ? 1 : 0];
  for (int i = 0; i < n; ++i) {
    const size_t q = (size_t)i;
    const double out = dbOf(S.map.ok ? S.map.out[q] : S.in->peak[q]);
    const float x = W.L + w * (float)i, top = W.my(out - 6);  // peaks stand 6 dB lower here, so that they and loudness share one picture
    if (top < W.mapB - .5f) {
      if (lims::look().colours == 0) {
        const float h = W.mapB - top, lowT = W.mapB - h * S.in->low[q], midT = lowT - h * S.in->mid[q];
        c->drawRect(SkRect::MakeLTRB(x, lowT, x + w + .3f, W.mapB), fill(kBands[0]));
        c->drawRect(SkRect::MakeLTRB(x, midT, x + w + .3f, lowT), fill(kBands[1]));
        c->drawRect(SkRect::MakeLTRB(x, top, x + w + .3f, midT), fill(kBands[2]));
      } else c->drawRect(SkRect::MakeLTRB(x, top, x + w + .3f, W.mapB), fill(songColour(S, i, 1)));
    }
    float y = W.mapT;
    if (S.map.ok) for (size_t k = 0; k < 3; ++k) {
      const float cut = std::min(S.map.cut[k][q] * 2.2f, (W.mapB - W.mapT) * .4f);
      if (cut > .2f) c->drawRect(SkRect::MakeXYWH(x, y, w + .3f, cut), fill(stage[k]));
      y += cut;
    }
  }
  if (S.map.ok && lims::look().marks) for (int k = 0; k < song::lim::kSlices; ++k) {
    float v = 0;
    for (int i = 0; i < 4; ++i) v = std::max(v, song::lim::hurt(i, S.map.raw[(size_t)i][(size_t)k]));
    const float sw = (W.R - W.L) / song::lim::kSlices;
    if (v >= 1) c->drawRect(SkRect::MakeXYWH(W.L + sw * (float)k + 1, W.mapB - 4, sw - 2, 4), fill(v >= 1.6f ? kBad : kNearly));
  }
  if (S.per) for (auto& s : S.secs) {
    const float x0 = W.x(s.a), x1 = W.x(s.b);
    const bool on = s.id == S.sel;
    if (s.off) { c->drawRect(SkRect::MakeLTRB(x0, W.mapT, x1, W.mapB), fill(withAlpha(kMapGround, .75f))); continue; }
    if (s.lufs > -100) c->drawRect(SkRect::MakeLTRB(x0 + 1, W.my(s.lufs) - (on ? 1.2f : .6f), x1 - 1, W.my(s.lufs) + (on ? 1.2f : .6f)), fill(white(on ? 1 : .55f)));
    if (on) c->drawRect(SkRect::MakeLTRB(x0 + .75f, W.mapT + .75f, x1 - .75f, W.mapB - .75f), stroke(SK_ColorWHITE, 1.5f));
  } else if (S.map.ok && S.map.lufs > -100) c->drawRect(SkRect::MakeLTRB(W.L, W.my(S.map.lufs) - .75f, W.R, W.my(S.map.lufs) + .75f), fill(SK_ColorWHITE));
  if (S.map.ok) {  // how loud, on a white label
    const float x = W.R - 88, y = clampd(S.per ? W.mapT + 8 : W.my(S.map.lufs), W.mapT + 8, W.mapB - 8);
    c->drawRect(SkRect::MakeLTRB(x, y - 7, W.R, y + 7), fill(SK_ColorWHITE));
    text(c, a, fmt("Song %.1f LUFS", S.map.lufs), W.R - 4, y + 3.4f, kOnWhite, 9.5f, 2, true);
  }
  if (lims::look().colours == 0 && W.mapB - W.mapT > 30) {  // the legend: small squares with names, on a ground of its own
    static const char* const kNames[3] = {"Bass", "Mid", "Highs"};
    c->drawRect(SkRect::MakeXYWH(W.L + 3, W.mapB - 17, 98, 12), fill(withAlpha(kMapGround, .8f)));
    for (int i = 0; i < 3; ++i) {
      const float x = W.L + 7 + (i == 0 ? 0 : i == 1 ? 34.f : 62.f);
      c->drawRect(SkRect::MakeXYWH(x, W.mapB - 14, 6, 6), fill(kBands[i]));
      text(c, a, kNames[i], x + 9, W.mapB - 8, white(.8f), 8.5f);
    }
  }
  if (S.old || S.busy) {
    c->drawRect(SkRect::MakeXYWH(W.L, W.mapT, S.busy ? 104 : 152, 16), fill(withAlpha(kMapGround, .9f)));
    text(c, a, S.busy ? "Listening to song\xE2\x80\xA6" : "Song has changed. Click Learn", W.L + 6, W.mapT + 11.5f, kNearly, 9.5f, 0, true);
  }
}
void drawSections(SkCanvas* c, const PicArgs& a, const lims::Song& S, const Rows& W) {
  if (S.secs.empty()) { text(c, a, "Song has no sections yet", W.L, W.secB - 4, white(.45f), 9.5f); return; }
  for (auto& s : S.secs) {
    const float x0 = W.x(s.a), x1 = W.x(s.b);
    const bool on = S.per && s.id == S.sel;
    c->save();
    c->clipRect(SkRect::MakeLTRB(x0, W.secT, x1 - 1, W.secB));
    c->drawRect(SkRect::MakeLTRB(x0, W.secT, x1 - 1, W.secB), fill(on ? SK_ColorWHITE : withAlpha(s.col, S.per ? s.off ? .15f : .5f : .28f)));
    c->drawRect(SkRect::MakeLTRB(x0, W.secT, x1 - 1, W.secT + 2), fill(s.col));
    const SkColor ink = on ? kOnWhite : white(s.off ? .4f : .85f);
    text(c, a, s.name, x0 + 4, W.secB - 3, ink, 9.5f, 0, on);
    if (S.per && x1 - x0 > 74) text(c, a, s.off ? "off" : s.lufs > -100 ? fmt("%.1f", s.lufs) : "", std::min(x1 - 5, W.R - 13), W.secB - 3, ink, 9.5f, 2, on);
    c->restore();
  }
}
void drawMeters(SkCanvas* c, const PicArgs& a, const lims::Song& S, const Rows& W) {
  for (int i = 0; i < 4; ++i) {
    const SkRect r = meter(W, i);
    text(c, a, kArtifact[i], r.left(), r.top() + 9, white(.7f), 9.5f);
    const float y = r.top() + 14, h = 5;
    c->drawRect(SkRect::MakeXYWH(r.left(), y, r.width(), h), fill(white(.08f)));
    c->drawRect(SkRect::MakeXYWH(r.left() + r.width() * .625f, y, r.width() * .375f, h), fill(withAlpha(kBad, .28f)));
    if (!S.map.ok) continue;
    const song::lim::Worst q = song::lim::worst(S.map, i);
    const float v = std::max(0.f, q.v), raw = S.map.raw[(size_t)i][(size_t)q.slice];
    c->drawRect(SkRect::MakeXYWH(r.left(), y, r.width() * std::min(1.f, v / 1.6f * .8f), h), fill(v >= 1.6f ? kBad : v >= 1 ? kNearly : kGood));
    text(c, a, fmt("%.1f", raw), r.right(), r.top() + 9, white(.95f), 9.5f, 2, true);
  }
}

void limPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const LimWall W(V{a.d, a.s}, z);
  if (W.shown()) {
    c->drawRect(SkRect::MakeLTRB(W.L, W.T, W.R, W.B), fill(withAlpha(SK_ColorBLACK, .25f)));
    for (int db : {-30, -20, -10}) hline(c, W.y(db), W.L, W.R, stroke(white(.06f), 1));
    hline(c, W.y(W.ceil), W.L, W.R, stroke(white(.75f), 1.2f));
  }
  if (W.one) { text(c, a, fmt("Ceiling %.1f dB", W.ceil), W.L, 15, white(.7f), 10); return; }
  const Rows Q(z);
  const lims::Song& S = lims::of(a.s.id);
  if (lims::look().map) drawSong(c, a, S, Q);
  drawSections(c, a, S, Q);
  c->drawRect(SkRect::MakeLTRB(Q.L, Q.barT, Q.R, Q.barB), fill(white(.05f)));
  drawMeters(c, a, S, Q);
  for (const Btn& b : buttons(S, z)) drawBtn(c, a, b);
}

void limHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const LimWall W(V{d, s}, z);
  if (!W.shown()) return;
  const double cLo = lo(d, "ceil", -12), gHi = hi(d, "gain", 24);
  o.push_back(handle("ceil", W.R - 12, W.y(W.ceil), SK_ColorWHITE, fmt("Ceiling %.1f dB", W.ceil), {"ceil"},
                     [W, cLo](DeviceState& s, SkPoint p, SkPoint) { s.v["ceil"] = clampd(W.db(p.y()), cLo, 0); }));
  const double at = LimWall::kQuietSound;
  o.push_back(handle("gain", W.L + 12, W.y(at + W.gain), d.color, fmt("Loudness +%.1f dB", W.gain), {"gain"},
                     [W, at, gHi](DeviceState& s, SkPoint p, SkPoint) { s.v["gain"] = clampd(W.db(p.y()) - at, 0, gHi); }));
}

// the engine tells {in, out, the lowest gain, what Level, Tips, Peaks and the Ceiling took in dB, how body and snaps leave in dB}
bool limTold(const std::vector<float>& r) { return r.size() >= 9 && r[0] > kQuiet; }

void limMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const LimWall W(V{a.d, a.s}, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<LimPast>();
  std::vector<LimPast::At>& v = std::static_pointer_cast<LimPast>(a.heard->kept)->v;
  const double now = a.heard->now;
  if (W.one) {
    if (v.empty() || now > v.back().t) v.push_back({now, (float)dbOf(a.heard->rep(1)), {0, (float)-dbOf(a.heard->rep(2)), 0}});
  } else if (v.empty() || now > v.back().t)
    v.push_back({now, (float)dbOf(a.heard->rep(1)), {(float)-a.heard->rep(3), (float)-a.heard->rep(4), (float)-(a.heard->rep(5) + a.heard->rep(6))}});
  size_t old = 0;
  while (old < v.size() && v[old].t < now - kSecs) ++old;
  v.erase(v.begin(), v.begin() + (long)old);
  if (v.empty()) return;
  const auto& stage = kStage[!W.one && lims::look().each ? 1 : 0];
  const float perSec = (W.R - W.L) / (float)kSecs;
  double sum[3] = {};
  for (size_t i = 0; i < v.size(); ++i) {
    const LimPast::At& q = v[i];
    const float x1 = W.R - (float)(now - q.t) * perSec, x0 = i ? W.R - (float)(now - v[i - 1].t) * perSec : x1 - 2;
    if (x1 <= W.L) continue;
    const float l = std::max({W.L, x0, x1 - perSec * .2f});
    double at = q.out;
    if (at > kLo && W.shown()) c->drawRect(SkRect::MakeLTRB(l, W.y(at), x1 + .3f, W.B), fill(kSound));
    for (int k = 2; k >= 0; --k) {  // the fast stage took last, so its part lies nearest to what is left
      const double cut = std::max(0.f, q.cut[k]);
      sum[k] += cut;
      if (cut > .05 && at > kLo && W.shown()) c->drawRect(SkRect::MakeLTRB(l, W.y(at + cut), x1 + .3f, W.y(at)), fill(stage[k]));
      at += cut;
    }
  }
  if (W.shown()) hline(c, W.y(W.ceil), W.L, W.R, stroke(SK_ColorWHITE, 1.2f));
  const LimPast::At& n = v.back();
  text(c, a, fmt("takes %.1f dB", n.cut[0] + n.cut[1] + n.cut[2]), W.R - (W.one ? 0 : 5), W.one ? 15 : W.B - 5, W.one ? stage[1] : SK_ColorWHITE, 10, 2, true);
  if (W.one) return;
  // which stage works most
  const double all = sum[0] + sum[1] + sum[2];
  const float b = Rows(z).barB, t = Rows(z).barT;
  if (all > .5) {
    static const char* const kNames[3] = {"Level", "Tips", "Peaks"};
    float x = W.L;
    for (int k = 0; k < 3; ++k) {
      const float w = (W.R - W.L) * (float)(sum[k] / all);
      c->drawRect(SkRect::MakeLTRB(x, t, x + w, b), fill(stage[k]));
      if (w > 44) text(c, a, kNames[k], x + 5, b - 3.5f, k ? kOnWarm : SK_ColorWHITE, 9.5f, 0, true);
      x += w;
    }
  }
  if (W.character() && W.shown()) {
    text(c, a, fmt("Body %+.1f", a.heard->rep(7)), W.L + 6, W.B - 5, SK_ColorWHITE, 10, 0, true);
    text(c, a, fmt("Snap %+.1f dB", a.heard->rep(8)), W.L + 64, W.B - 5, kSnap, 10, 0, true);
  }
}

// a click: the boxes, a section, a meter (goes to its worst place), a place in the song
bool limTap(const DeviceDef&, DeviceState& s, SkSize z, SkPoint p, std::vector<std::string>&) {
  lims::Song& S = lims::of(s.id);
  lims::Look& k = lims::look();
  const Rows W(z);
  auto go = [&](const char* what, const std::string& sec = "", double v = 0) { if (lims::act) lims::act(s.id, what, sec, v); };
  for (const Btn& b : buttons(S, z)) if (b.r.makeOutset(1, 3).contains(p.x(), p.y())) {
    const std::string id = b.id;
    if (id == "map") { k.map = !k.map; if (!k.map) k.wall = true; }
    else if (id == "wall") { k.wall = !k.wall; if (!k.wall) k.map = true; }
    else if (id == "marks") k.marks = !k.marks;
    else go(b.id, S.sel, b.r.left());
    return true;
  }
  if (edgeAt(S, W, p) >= 0 || onLoud(S, W, p)) return false;  // it is taken and pulled (limPress)
  if (p.y() >= W.secT && p.y() < W.secB) {
    const int i = sectionAt(S, W, p.x());
    if (i < 0) return false;
    if (S.per) go("pick", S.secs[(size_t)i].id); else go("go", "", S.secs[(size_t)i].a);
    return true;
  }
  if (k.map && p.y() >= W.mapT && p.y() < W.mapB) { if (S.in) go("go", "", W.f(p.x())); else go("scan"); return true; }
  for (int i = 0; i < 4 && S.map.ok; ++i) if (meter(W, i).contains(p.x(), p.y())) { go("go", "", (song::lim::worst(S.map, i).slice + .2) / song::lim::kSlices); return true; }
  return false;
}
// what a press takes hold of: the end of a section, the white line of the loudness
bool limPress(const DeviceDef& d, const DeviceState& s, SkSize z, SkPoint p, PicHandle& h) {
  const lims::Song& S = lims::of(s.id);
  const Rows W(z);
  if (const int e = edgeAt(S, W, p); e >= 0) {
    h = handle("edge", p.x(), p.y(), SK_ColorWHITE, "", {}, nullptr);
    h.view = true;
    const std::string sec = S.secs[(size_t)e].id;
    h.set = [W, sec](DeviceState& s, SkPoint p, SkPoint) { if (lims::act) lims::act(s.id, "edge", sec, W.f(p.x())); };
    h.letGo = [](DeviceState& s) { if (lims::act) lims::act(s.id, "edged", "", 0); };
    return true;
  }
  if (onLoud(S, W, p)) {
    const double from = V{d, s}("gain", 0), top = hi(d, "gain", 24), per = (kMapHi - kMapLo) / (W.mapB - W.mapT - 4);
    h = handle("loud", p.x(), p.y(), d.color, "Loudness", {"gain"}, [from, top, per](DeviceState& s, SkPoint, SkPoint dd) { s.v["gain"] = clampd(from - dd.y() * per, 0, top); });
    return true;
  }
  return false;
}
const char* limSays(const DeviceState& s, SkSize z, SkPoint p) {
  const lims::Song& S = lims::of(s.id);
  const Rows W(z);
  for (const Btn& b : buttons(S, z)) if (b.r.contains(p.x(), p.y())) return b.tip;
  if (onLoud(S, W, p)) return "Loudness: pull line up or down";
  if (p.y() >= W.secT && p.y() < W.secB && !S.secs.empty()) return S.per ? S.copying ? "Click: gets same settings" : "Click: dials are for this section. Again: for whole song" : "Click: play from here";
  if (lims::look().map && p.y() >= W.mapT && p.y() < W.mapB) return S.in ? "Click: play from here" : "Click: listens to song once and shows it";
  if (S.map.ok) for (int i = 0; i < 4; ++i) if (meter(W, i).contains(p.x(), p.y())) {
    static const char* const kSays[4] = {"How much hits lose of their peak. Click: worst place", "How much lows lose against rest. Click: worst place", "New overtones against what music hides. Click: worst place",
                                         "How much highs move in level. Click: worst place"};
    return kSays[i];
  }
  return nullptr;
}
const char* limSlides(const DeviceState& s, SkSize z, SkPoint p) { return edgeAt(lims::of(s.id), Rows(z), p) >= 0 ? "Drag: moves border, in song too" : nullptr; }
double limPlace(const DeviceDef&, const DeviceState&, const PicClock& k) { return lims::look().map && lims::placeOf ? lims::placeOf(k.beat) : -1; }
SkRect limHead(SkCanvas* c, SkSize z, const PicArgs&, double place) {
  const Rows W(z);
  const float x = W.x(place);
  if (c) c->drawRect(SkRect::MakeLTRB(x - .75f, W.mapT, x + .75f, W.mapB), fill(SK_ColorWHITE));
  return SkRect::MakeLTRB(x - 2, W.mapT, x + 2, W.mapB);
}
}  // namespace

void limiterPics(std::map<std::string, InstPic>& o) {
  InstPic p{kWide, limPaint, limHandles};
  p.tapFirst = true;
  p.tap = limTap;
  p.press = limPress;
  p.says = limSays;
  p.slides = limSlides;
  p.place = limPlace;
  p.head = limHead;
  p.told = limTold;
  p.move = limMove;
  o["mlim"] = p;
  p.told = [](const std::vector<float>& r) { return r.size() >= 3 && r[0] > kQuiet; };
  p.width = 230;
  p.jump = InstPic::Near;
  p.tapFirst = false;
  p.tap = nullptr;
  p.press = nullptr;
  p.says = p.slides = nullptr;
  p.place = nullptr;
  p.head = nullptr;
  o["slim"] = p;
}
}  // namespace fn::dev
