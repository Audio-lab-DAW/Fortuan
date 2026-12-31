// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the picture of the Echo (type ech), Ilja's pick EV1 TH3 CD1 of 28 Dec 2026 (engine/core/dev_echo.h).
// Two bars of the song: the notes on top (lit = it echoes; a click changes that), under them the track as it sounds, then one row
// for every echo, exactly where it is heard. Drag a row sideways for the time, up or down for more or fewer of them. Where the
// echoes step back for the melody or for the next chord the rows are smaller. The song comes with echo_song.h.
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "core/note_name.h"
#include "devices/echo_song.h"
#include "devices/inst_pics_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
std::map<std::string, EchoSong>& songs() { static std::map<std::string, EchoSong> m; return m; }

constexpr struct { double b; const char* name; } kTimes[] = {{.125, "1/32"}, {1. / 6, "1/16 triplet"}, {.25, "1/16"}, {1. / 3, "1/8 triplet"}, {.375, "1/16 dotted"}, {.5, "1/8"}, {2. / 3, "1/4 triplet"},
    {.75, "1/8 dotted"}, {1, "1/4"}, {4. / 3, "1/2 triplet"}, {1.5, "1/4 dotted"}, {2, "1/2"}, {3, "1/2 dotted"}, {4, "1 bar"}};

// no song at hand (a card in the browser): a phrase over two chords
const EchoSong& example() {
  static const EchoSong e = [] {
    EchoSong s;
    static const struct { double b, l; int pc; bool last, off; } n[] = {{0, .4, 9, false, false}, {.5, .4, 0, false, false}, {1, .9, 4, true, false}, {4, .4, 2, false, false}, {4.5, .4, 7, false, false}, {5, .9, 11, true, false}};
    s.wave.assign((size_t)((EchoSong::kBack + EchoSong::kLen) * EchoSong::kBins), 0.f);
    s.chords = {{0, 1 << 9 | 1 | 1 << 4, "Am"}, {4, 1 << 7 | 1 << 11 | 1 << 2, "G"}};
    for (auto& q : n) {
      s.chips.push_back({q.b, q.b + q.l, q.pc, false, q.last, q.off, false, ""});
      for (double t = 0; t < q.l + .15; t += 1. / EchoSong::kBins) s.wave[(size_t)((q.b + EchoSong::kBack + t) * EchoSong::kBins)] = (float)std::max(.08, 1 - t * .7);
    }
    return s;
  }();
  return e;
}

struct Rows {
  const EchoSong& e;
  double beat, rep, room, swing, lean;
  std::string feed, side;
  bool minds;
  int n;
  float w, top = 57, foot, h;  // the rows: where they begin and end, the height of one
  static constexpr float kChipT = 5, kChipB = 19, kWaveT = 23, kWaveB = 53;
  Rows(const V& v, SkSize z) : e([&]() -> const EchoSong& { const EchoSong* s = echoSong(v.s.id); return s ? *s : example(); }()),
      beat(std::max(.02, v("beat", .75))), rep(v("rep", 50)), room(v("room", 55) / 100), swing(v("swing", 0) / 100), lean(v("lean", 0) / 100),
      feed(v.text("feed", "all")), side(v.text("side", "Bounce")), minds(v.text("minds", "1") == "1"), n(echoCount(rep)), w(z.width()), foot(z.height() - 15) {
    h = std::min(30.f, (foot - top) / (float)n);
  }
  bool lit(const EchoSong::Chip& c) const { return feed == "all" || (feed == "ends" ? c.last : c.own); }
  float x(double b) const { return (float)((b - e.from) / EchoSong::kLen) * w; }
  double at(int k) const { return k * beat + (k % 2 ? 0 : swing * beat / 3) + lean * .25; }  // the k-th echo, beats after its note (dev_echotape.h, a row that leans)
  int row(SkPoint p) const { const int i = (int)std::floor((p.y() - top) / h); return p.y() >= top && i < n ? i : -1; }
  int chip(SkPoint p) const {
    if (p.y() > kChipB + 2) return -1;
    int best = -1;
    for (int i = 0; i < (int)e.chips.size(); ++i) if (const auto& c = e.chips[(size_t)i]; p.x() >= x(c.b) - 1 && p.x() <= std::max(x(c.e), x(c.b) + 6)) best = i;
    return best;
  }
};

constexpr SkColor kDeep = 0xff16323c, kInk = 0xff101216, kAsk = 0xffffcf5a;  // colour: a picture's own screen is dark in every theme
SkColor rowColor(SkColor col, int k) { return ui::mix(kDeep, col, 1 - std::min(.72f, .1f * (float)k)); }

void waveIn(SkCanvas* c, const std::vector<float>& v, float x0, float step, float mid, float half, const SkPaint& p) {
  SkPathBuilder b;
  for (size_t i = 0; i < v.size(); ++i) if (const float a = v[i] * half; a > .25f) b.addRect(SkRect::MakeLTRB(x0 + (float)i * step, mid - a, x0 + (float)(i + 1) * step - .4f, mid + a));
  c->drawPath(b.detach(), p);
}

void rowsPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const V v{a.d, a.s};
  const Rows R(v, z);
  const EchoSong& e = R.e;
  const double len = EchoSong::kLen, back = EchoSong::kBack;
  for (size_t i = 0; i < e.chords.size(); ++i) {
    const float x0 = std::max(0.f, R.x(e.chords[i].b)), x1 = i + 1 < e.chords.size() ? std::min(R.w, R.x(e.chords[i + 1].b)) : R.w;
    if (x1 <= 0 || x0 >= R.w) continue;
    if (i & 1) c->drawRect(SkRect::MakeLTRB(x0, 0, x1, z.height()), fill(white(.035f)));
    if (x1 - x0 > 18) text(c, a, e.chords[i].name, x0 + 5, z.height() - 4.5f, white(.6f), 9.5f);
  }
  for (int b = 0; b <= (int)len; ++b) vline(c, R.x(e.from + b), 0, R.foot, stroke(white(b % 4 ? .05f : .13f), 1));

  // the notes, and which part of the sound goes into the echo
  const size_t bins = e.wave.size(), nBack = (size_t)(back * EchoSong::kBins), nShow = (size_t)(len * EchoSong::kBins);
  std::vector<uint8_t> in(bins, R.feed == "all" || (R.feed == "ends" && e.chips.empty())), off(bins, 0);
  for (size_t i = 0; i < e.chips.size(); ++i) {
    const EchoSong::Chip& q = e.chips[i];
    const bool on = R.lit(q);
    const double till = std::min(q.e + (q.sound ? 0 : .5), i + 1 < e.chips.size() && e.chips[i + 1].b > q.b + .06 ? e.chips[i + 1].b : 1e9);
    if (on) for (long k = std::max(0L, (long)((q.b - e.from + back) * EchoSong::kBins)), z1 = std::min((long)bins, (long)((till - e.from + back) * EchoSong::kBins)); k < z1; ++k) { in[(size_t)k] = 1; off[(size_t)k] = q.off; }
    const float x0 = R.x(q.b), x1 = std::max(x0 + 4, R.x(q.e) - 1);
    if (x1 < 0 || x0 > R.w) continue;
    const SkRect r = SkRect::MakeLTRB(x0 + .5f, Rows::kChipT, x1, Rows::kChipB);
    c->drawRoundRect(r, 2, 2, fill(on ? a.col : white(.13f)));
    if (!q.sound && r.width() > 13) text(c, a, noteClass(q.pc), r.centerX(), Rows::kChipB - 3.6f, on ? kInk : white(.6f), 9, 1, true);
  }
  const float step = R.w / (float)nShow;
  std::vector<float> dry(e.wave.begin() + (long)std::min(bins, nBack), e.wave.begin() + (long)std::min(bins, nBack + nShow));
  waveIn(c, dry, 0, step, (Rows::kWaveT + Rows::kWaveB) / 2, (Rows::kWaveB - Rows::kWaveT) / 2, fill(white(.82f)));

  // the chord that rules at a beat
  auto chordAt = [&](double b) { int k = -1; for (size_t i = 0; i < e.chords.size() && e.chords[i].b <= b + 1e-6; ++i) k = (int)i; return k; };
  std::vector<int> ch(nShow);
  for (size_t i = 0; i < nShow; ++i) ch[i] = chordAt(e.from + (double)i / EchoSong::kBins);
  const EchoSong::Chip* first = nullptr;
  for (auto& q : e.chips) if (R.lit(q) && q.b >= e.from - 1e-6 && q.b < e.from + len) { first = &q; break; }
  for (int k = 1; k <= R.n; ++k) {
    const float y0 = R.top + (float)(k - 1) * R.h, mid = y0 + R.h / 2;
    hline(c, y0 + R.h - 1, 0, R.w, stroke(white(.05f), 1));
    const long d = std::lround(R.at(k) * EchoSong::kBins);
    // drawn on a dB scale: the last echoes stay in sight
    const double lev = std::pow(std::max(.05, R.rep / 100), k - 1), sight = std::pow(lev, .42);
    std::vector<float> w(nShow, 0.f);
    for (size_t i = 0; i < nShow; ++i) {
      const long s = (long)(i + nBack) - d;
      if (s < 0 || s >= (long)bins || !in[(size_t)s]) continue;
      double g = sight * std::pow(10, -R.room * std::min(1.f, dry.size() > i ? dry[i] * 1.5f : 0.f) * 20 * .42 / 20);
      if (R.minds && off[(size_t)s] && ch[i] != chordAt(e.from - back + (double)s / EchoSong::kBins)) g *= .45;
      w[i] = (float)(e.wave[(size_t)s] * g);
    }
    waveIn(c, w, 0, step, mid, R.h / 2 - 1.5f, fill(rowColor(a.col, k - 1)));
    if (R.side == "Bounce" && R.h > 11) text(c, a, k & 1 ? "L" : "R", 4, mid + 3.2f, white(.45f), 8.5f);
    if (first) {
      const float x = R.x(first->b + R.at(k));
      if (k == 1 && x > R.x(first->b)) hline(c, y0 + 3, R.x(first->b), x, stroke(white(.4f), 1));
      if (x < R.w) c->drawRect(SkRect::MakeXYWH(x - .75f, y0 + 1, 1.5f, R.h - 3), fill(white(.8f)));
      if (k == 1 && x < R.w - 70) {
        const std::string t = echoTime(R.beat, picTempo());
        const float tw = 5.3f * (float)t.size() + 8;
        c->drawRoundRect(SkRect::MakeXYWH(x + 3, y0 + 1, tw, 13), 2, 2, fill(white(.92f)));
        text(c, a, t, x + 3 + tw / 2, y0 + 11, kInk, 9, 1, true);
      }
    }
  }
  if (!first && R.feed != "all" && !a.thumb)
    text(c, a, e.chips.empty() ? "Hold Throw while the song plays" : R.feed == "ends" ? "No phrase ends here" : "Click a note above: it echoes", R.w / 2, R.top + 40, kAsk, 10.5f, 1);
}

void noHandles(const DeviceDef&, const DeviceState&, SkSize, const PicUi&, std::vector<PicHandle>&) {}

// a row in the hand: the first way it goes decides between time and repeats
bool rowPress(const DeviceDef& d, const DeviceState& s, SkSize z, SkPoint p, PicHandle& held) {
  const V v{d, s};
  const Rows R(v, z);
  const int k = R.row(p);
  if (k < 0) return false;
  held = PicHandle();
  held.id = "row";
  held.x = p.x();
  held.y = p.y();
  held.keys = {"beat", "rep"};
  held.look = PicHandle::Box;
  auto way = std::make_shared<int>(0);
  const double beat = R.beat, rep = R.rep, per = EchoSong::kLen / R.w / (k + 1), lo_ = lo(d, "beat", .05), hi_ = hi(d, "beat", 4);
  held.set = [way, beat, rep, per, lo_, hi_](DeviceState& q, SkPoint, SkPoint by) {
    if (!*way && std::max(std::fabs(by.x()), std::fabs(by.y())) > 3) *way = std::fabs(by.x()) >= std::fabs(by.y()) ? 1 : 2;
    if (*way == 1) q.v["beat"] = std::clamp(echoSnap(beat + by.x() * per), lo_, hi_);
    if (*way == 2) q.v["rep"] = std::clamp(rep - by.y() * .45, 0.0, 95.0);
  };
  return true;
}

bool chipTap(const DeviceDef& d, DeviceState& s, SkSize z, SkPoint p, std::vector<std::string>& keys) {
  const V v{d, s};
  const Rows R(v, z);
  const int i = R.chip(p);
  if (i < 0 || R.e.chips[(size_t)i].at.empty()) return false;
  keys.push_back("echo:" + R.e.chips[(size_t)i].at);  // the dock changes the song (song/echo_parts.h)
  return true;
}

const char* rowSlides(const DeviceState& s, SkSize z, SkPoint p) {
  const DeviceDef* d = Catalog::get().fx("ech");
  if (!d) return nullptr;
  const V v{*d, s};
  return Rows(v, z).row(p) >= 0 ? "Drag sideways: time. Up or down: repeats" : nullptr;
}

double headPlace(const DeviceDef&, const DeviceState& s, const PicClock& at) {
  const EchoSong* e = echoSong(s.id);
  const double u = e ? (at.beat - e->from) / EchoSong::kLen : -1;
  return u >= 0 && u < 1 ? u : -1;
}
SkRect headDraw(SkCanvas* c, SkSize z, const PicArgs&, double u) {
  const float x = (float)u * z.width();
  if (c) playline(c, x, 0, z.height() - 14);
  return SkRect::MakeXYWH(x - 1, 0, 4, z.height());
}
}  // namespace

const EchoSong* echoSong(const std::string& id) { auto it = songs().find(id); return id.empty() || it == songs().end() ? nullptr : &it->second; }
void setEchoSong(const std::string& id, EchoSong v) {
  if (songs().size() > 64) songs().clear();
  songs()[id] = std::move(v);
}

double echoSnap(double v) {
  for (auto& t : kTimes) if (std::fabs(t.b / v - 1) < .05) return t.b;
  return v;
}
std::string echoTime(double v, double bpm) {
  for (auto& t : kTimes) if (std::fabs(t.b / v - 1) < 1e-4) return t.name;
  return msText(v * 60 / std::max(20.0, bpm));
}
int echoCount(double rep) {
  const double f = rep / 100;
  return f < .06 ? 1 : f >= .99 ? 8 : std::clamp((int)std::ceil(std::log(.07) / std::log(f)), 1, 8);
}

void echoRowsPic(std::map<std::string, InstPic>& o) {
  InstPic p{372, rowsPaint, noHandles};
  p.press = rowPress;
  p.tap = chipTap;
  p.slides = rowSlides;
  p.place = headPlace;
  p.head = headDraw;
  o["ech"] = p;
}

}  // namespace fn::dev
