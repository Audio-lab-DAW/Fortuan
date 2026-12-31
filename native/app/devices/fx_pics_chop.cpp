// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Chop's picture (Ilja's pick, 28 Dec 2026: "pieces in rows", easier to understand, with more numbers). The lowest row
// is what you play, white. Every row over it is one repeat of it, cut into pieces: moved right is later (blue), a row further is the
// next repeat at its next pitch (violet), and how loud it stands is amber. When the pitch goes down, the rows go down too. One hit is
// followed: a white frame shows where it is cut out, blue arrows lead to each of its repeats. The pieces come from the engine's own
// rule (engine/core/chop_plan.h) read back through the sound that was heard, so what lands in a row is what lands in the song.
#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>

#include "../../engine/core/chop_plan.h"
#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr int kMostRows = 3;
constexpr SkColor kRowCol[kMostRows] = {0xffff7eb0, 0xffd67cf5, 0xff9d86ff};  // colour: one colour per repeat, on the pictures' dark ground
constexpr const char* kAfter[8] = {"1/16", "1/8T", "1/8", "1/8d", "1/4", "1/2", "1", "2"};

struct Rows {
  float L = 72, R, T = 24, B, h;  // h: the height of one row
  int n;                          // how many repeats are shown
  double cut, after, pitch, soft, scat, rep, room, mix, win;  // cut, after, win in beats
  int dir;
  bool sides, down;
  Rows(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    R = z.width() - 8; B = z.height() - 24;
    cut = al::chop::cutBeats(v.text("cut", "1/16")); after = al::chop::afterBeats(v.text("after", "1/8d"));
    pitch = std::round(clampd(v("pitch", 12), -12, 12)); soft = clampd(v("soft", 50) / 100, 0, 1); scat = clampd(v("scat") / 100, 0, 1);
    rep = clampd(v("rep", 45) / 100, 0, 1); room = clampd(v("room", 40) / 100, 0, 1); mix = clampd(v("mix", 35) / 100, 0, 1);
    const std::string q = v.text("dir", "forward"), e = v.text("sides", "1");
    dir = q == "back" ? 1 : q == "both" ? 2 : 0;
    sides = s.v.count("sides") ? s.v.at("sides") > 0 : e == "1" || e == "true";
    win = after <= 1 ? 4 : after <= 2 ? 8 : 16;
    n = 1;
    while (n < kMostRows && std::pow(fall(), n) > .12) ++n;
    down = pitch < 0;
    h = (B - T) / ((float)n + 1.25f);
  }
  double fall() const { return rep * (sides ? .92 : .8); }  // what a repeat keeps of the one before
  double rate() const { return std::exp2(pitch / 12); }
  float x(double beat) const { return L + (R - L) * (float)(beat / win); }     // beat: from the window's start
  float tall(int k) const { return k ? h * .8f : h; }
  float foot(int k) const { return down ? T + h * (1.05f + (k ? .2f + (float)k : 0.f)) : B - (k ? h * (1.25f + (float)(k - 1)) : 0); }
  double wet(int k) const { return (mix < .5 ? mix * 2 : 1) * 1.5 * std::pow(fall(), k - 1); }
  double dry() const { return mix < .5 ? 1 : 2 - mix * 2; }
  std::string pitches(int k) const { return num::up(pitch * k, "notes"); }
};

// how loud the sound was at a beat
struct Past2 {
  struct At { double beat; float v; };
  std::deque<At> v;
  double top = 1e-3, shown = 0, t = 0;
  double at(double beat) const {
    if (v.empty() || beat < v.front().beat || beat > v.back().beat + .1) return 0;
    const auto i = std::lower_bound(v.begin(), v.end(), beat, [](const At& a, double b) { return a.beat < b; });
    if (i == v.end()) return v.back().v / top;
    if (i == v.begin()) return i->v / top;
    const At& p = *std::prev(i);
    return (p.v + (i->v - p.v) * (beat - p.beat) / std::max(1e-9, i->beat - p.beat)) / top;
  }
};
// a kick, a clap and hats, for the picture at rest
double example(double beat) {
  if (beat < 0) return 0;
  const double b = std::fmod(beat, 4.), q = std::fmod(b, 1.), e = std::fmod(b, .5);
  return std::max({(((int)b & 1) ? .75 : 1.) * std::exp(-q * 5), .3 * std::exp(-e * 14)});
}

struct Look {
  const Rows& R;
  const Past2* past;  // null: the example
  double env(double beat) const { return past ? past->at(beat) : example(beat); }
  al::chop::Piece piece(long long st) const { return al::chop::pieceAt(st, R.after, R.dir, R.scat, R.sides); }
  // repeat k as loud as it is at `beat`, before its own level: the piece that lies there, read where it was cut
  double loud(double beat, int k) const {
    if (!k) return env(beat);
    const long long st = (long long)std::floor(beat / R.cut + 1e-7);
    const al::chop::Piece p = piece(st);
    if (!p.there) return 0;
    const double in = beat - (double)st * R.cut, u = in / R.cut, src = (double)st * R.cut - p.ago, e = clampd(.03 + .47 * R.soft * R.soft, .03, .5);
    return loud(p.back ? src + (R.cut - in) * R.rate() : src + in * R.rate(), k - 1) * std::min({1., u / e, (1 - u) / e});
  }
};

// from: the window's first beat; now: where the song is, or beyond the window while nothing plays
void rows(SkCanvas* c, const PicArgs& a, const Rows& R, const Look& K, double from, double now, bool live) {
  const float px = (float)(R.win / (R.R - R.L));  // beats in a point
  for (int k = 0; k <= R.n; ++k) {
    const float y = R.foot(k);
    c->drawRect(SkRect::MakeLTRB(R.L, y - R.tall(k), R.R, y), fill(k ? withAlpha(kRowCol[k - 1], .08f) : white(.05f)));
  }
  for (int b = 0; b <= R.win; ++b) vline(c, R.x(b), R.T, R.B, stroke(white(b % 4 ? .07f : .18f), 1));
  const double end = std::min(from + R.win, now);
  SkPathBuilder you;
  for (float x = R.L; x < R.R; x += 1.5f) {
    const double b = from + (x - R.L) * px;
    if (b > end) break;
    if (const float h = R.h * .95f * (float)std::pow(clampd(K.env(b), 0, 1), .7); h > .4f) you.addRect(SkRect::MakeLTRB(x, R.foot(0) - h, x + 1.5f, R.foot(0)));
  }
  c->drawPath(you.detach(), fill(white(.35f + .6f * (float)R.dry())));
  // the hit to follow: the newest loud one whose first repeat has landed; at rest the first beat's
  const long long st0 = (long long)std::floor(from / R.cut + 1e-7), many = std::llround(R.win / R.cut);
  long long best = -1;
  double score = 0;
  for (long long st = st0; st < st0 + many; ++st) {
    const double b = (double)st * R.cut;
    const al::chop::Piece p = K.piece(st);
    if (!p.there || b > end || b - p.ago < from - 1e-6) continue;
    const double pk = K.env(b - p.ago + .15 * R.cut);  // a piece that begins with a hit is the easiest to follow
    const double s = pk < .35 ? 0 : live ? 1 + (b - from) : pk;
    if (s > score + 1e-9) { score = s; best = st; }
  }
  const long long hop = std::llround(R.after / R.cut);
  auto follows = [&](int k, long long st) { return best >= 0 && st == (long long)std::floor(((double)best * R.cut + (k - 1) * R.after) / R.cut + 1e-6); };
  const float w = R.x(R.cut) - R.L;
  for (int k = 1; k <= R.n; ++k) {
    const float y = R.foot(k), tall = R.tall(k), amp = (float)std::min(1.05, .35 + .65 * R.wet(k));
    SkPathBuilder calm, bright;
    for (long long st = st0; st < st0 + many; ++st) {
      const double b = (double)st * R.cut;
      if (b > end || !K.piece(st).there) continue;
      const bool here = live && now >= b && now < b + R.cut, mine = follows(k, st);
      const float x = R.x(b - from);
      if (here || mine) c->drawRect(SkRect::MakeLTRB(x + .5f, y - tall, x + w - .5f, y), fill(withAlpha(kRowCol[k - 1], here ? .4f : .26f)));
      SkPathBuilder& to = here || mine ? bright : calm;
      const float dx = std::max(1.f, w / 14);
      bool any = false;
      for (float q = 0; q < w - 1; q += dx) {
        const double at = b + q / w * R.cut;
        const double du = 1 - R.room * .92 * std::min(1., K.env(at) * 1.4);
        const float h = tall * amp * (float)(std::pow(clampd(K.loud(at, k), 0, 1), .7) * du);
        if (h > .4f) { to.addRect(SkRect::MakeLTRB(x + .5f + q, y - h, x + .5f + std::min(q + dx, w - 1), y)); any = true; }
      }
      if (any) to.addRect(SkRect::MakeLTRB(x + .5f, y - 1, x + w - .5f, y));
    }
    c->drawPath(calm.detach(), fill(withAlpha(kRowCol[k - 1], .5f)));
    c->drawPath(bright.detach(), fill(kRowCol[k - 1]));
  }
  // follow it
  if (best >= 0) {
    const al::chop::Piece p = K.piece(best);
    const double b0 = (double)best * R.cut;
    float x0 = R.x(b0 - p.ago - from);
    c->drawRect(SkRect::MakeLTRB(x0, R.foot(0) - R.tall(0), std::min(R.R, x0 + std::max(3.f, w * (float)R.rate())), R.foot(0)), stroke(SK_ColorWHITE, 1.4f));
    for (int k = 1; k <= R.n; ++k) {
      const float x = R.x(std::floor((b0 + (k - 1) * R.after) / R.cut + 1e-6) * R.cut - from), y = R.foot(k), tall = R.tall(k);
      if (x > R.R - 4) break;
      c->drawRect(SkRect::MakeLTRB(x + .5f, y - tall, x + w - .5f, y), stroke(SK_ColorWHITE, 1.4f));
      if (R.sides && w > 11) text(c, a, K.piece(best + (k - 1) * hop).side < 0 ? "R" : "L", x + w / 2, y - tall + 9, SK_ColorWHITE, 8.5f, 1, true);
      const float gap = R.down ? (R.foot(k - 1) + y - tall) / 2 : (y + R.foot(k - 1) - R.tall(k - 1)) / 2;
      c->drawLine(x0, gap, x - 2, gap, stroke(num::kTime, 2));
      c->drawLine(x0, gap - 2.5f, x0, gap + 2.5f, stroke(num::kTime, 1.6f));
      num::head(c, x + 3, gap, 0, num::kTime, 3.2f);
      x0 = x;
    }
  }
  for (int k = 1; k <= R.n; ++k) num::chip(c, a, num::db(20 * std::log10(std::max(1e-3, R.wet(k)))), R.R - 1, R.foot(k) - R.tall(k) + 8, num::kLevel, 2);
  if (live) c->drawRect(SkRect::MakeXYWH(R.x(now - from) - .7f, R.T, 1.4f, R.B - R.T), fill(SK_ColorWHITE));
}

void names(SkCanvas* c, const PicArgs& a, const Rows& R, SkSize z) {
  static constexpr const char* kName[kMostRows] = {"1st repeat", "2nd repeat", "3rd repeat"};
  text(c, a, "Each row is one repeat of what you play, in pieces", 8, 14, white(.75f), 9.5f);
  for (int k = 1; k <= R.n; ++k) {
    const float y = R.foot(k) - R.tall(k) / 2, gap = std::min(11.f, R.tall(k) / 2.9f);
    text(c, a, kName[k - 1], 8, y + 3 - gap, kRowCol[k - 1], 9);
    text(c, a, R.pitches(k), 8, y + 3, num::kPitch, 9);
    text(c, a, num::ms(R.after * k * beatSecs()), 8, y + 3 + gap, num::kTime, 9);
  }
  const float y = z.height() - 7;
  text(c, a, "After " + num::ms(R.after * beatSecs()), 8, y, num::kTime, 10);
  text(c, a, "Pieces " + num::ms(R.cut * beatSecs()), (R.L + R.R) / 2, y, white(.8f), 10, 1);
  text(c, a, R.pitch == 0 ? std::string("Same pitch") : num::up(R.pitch, "each time"), R.R, y, num::kPitch, 10, 2);
}

void chopPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Rows R(a.d, a.s, z);
  names(c, a, R, z);
  if (a.under) return;
  text(c, a, "You play", 8, R.foot(0) - R.tall(0) / 2 + 3, SK_ColorWHITE, 9);
  rows(c, a, R, Look{R, nullptr}, 0, 1e9, false);
}

bool chopTold(const std::vector<float>& r) { return r.size() >= 4 && (r[0] > kQuiet || r[1] > kQuiet); }
double chopWaits(const DeviceDef& d, const DeviceState& s) { return Rows(d, s, {300, 200}).after * beatSecs(); }

void chopMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 4) return;
  const Rows R(a.d, a.s, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<Past2>();
  Past2& P = *std::static_pointer_cast<Past2>(a.heard->kept);
  const double in = a.heard->rep(0), beat = a.heard->rep(3);
  if (!P.v.empty() && (beat < P.v.back().beat - 1e-3 || beat > P.v.back().beat + 2)) P.v.clear();  // the song jumped
  if (P.v.empty() || beat > P.v.back().beat) P.v.push_back({beat, (float)in});
  while (P.v.size() > 1 && P.v.front().beat < beat - R.win - 3 * R.after - 2) P.v.pop_front();
  P.top = std::max({1e-3, P.top * .998, in});
  P.shown = std::max(in, P.shown * std::exp(-std::max(0., a.heard->now - P.t) * 2.5));
  P.t = a.heard->now;
  const float y = R.foot(0) - R.tall(0) / 2;
  text(c, a, "You play", 8, y - 3, SK_ColorWHITE, 9);
  text(c, a, num::db(dbOf(P.shown)), 8, y + 9, num::kLevel, 9);
  rows(c, a, R, Look{R, &P}, std::floor(beat / R.win + 1e-6) * R.win, beat, true);
}

void chopHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Rows R(d, s, z);
  const float x = std::min(R.R - 8, R.x(R.after) + (R.x(R.cut) - R.L) / 2), y = R.foot(1) - R.tall(1) / 2;
  std::string later;
  if (const ChoiceDef* q = d.choice("after")) for (auto& e : q->opts) if (al::chop::afterBeats(e.first) == R.after) later = e.second;
  o.push_back(handle("lay", x, y, kRowCol[0], "After " + later + ", " + num::up(R.pitch, "notes"), {"c:after", "pitch"}, [R, x](DeviceState& s, SkPoint p, SkPoint go) {
    const double want = std::max(.1, R.after + (p.x() - x) / (R.R - R.L) * R.win);
    int best = 0;
    for (int i = 0; i < 8; ++i) if (std::fabs(std::log(al::chop::afterBeats(kAfter[i]) / want)) < std::fabs(std::log(al::chop::afterBeats(kAfter[best]) / want))) best = i;
    s.s["after"] = kAfter[best];
    s.v["pitch"] = std::round(clampd(R.pitch - go.y() / 7, -12, 12));
  }));
}
}  // namespace

void chopPics(std::map<std::string, InstPic>& o) {
  InstPic p{330, chopPaint, chopHandles};
  p.told = chopTold;
  p.move = chopMove;
  p.waits = chopWaits;
  o["chop"] = p;
}
}  // namespace fn::dev
