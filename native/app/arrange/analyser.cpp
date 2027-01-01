// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the see-through analyser (see analyser.h). Sizes, scales, colours and texts are the web app's.
#include "mixer/blind.h"
#include "arrange/analyser.h"
#include "core/ui/materials.h"
#include "core/ui/flat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "arrange/draw_util.h"
#include "frame/json.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkGradientShader.h"
#include "yoga/Yoga.h"
#include "core/ui/win_tab.h"
#include "core/ui/anim.h"
#include "core/ui/glass_windows.h"
#include "core/safe_text.h"

namespace fn::ui {

namespace {
constexpr float kTop = -24, kSilent = -104, kHead = 28, kMinW = 240, kMinH = 120;
constexpr double kHoldOn = 1.8;  // seconds the pictures stay after the sound ended
constexpr double kSlide = .14, kStay = .4, kFirst = 2;  // the row: its slide, how long it waits after the pointer left, after opening
constexpr float kRest = .55f, kSolid = .86f;            // how much of the ground is there: the pointer away, on it
constexpr int kP = song::LiveSpectrum::P;

const Icon kAdd{16, {{"M8 3v10M3 8h10", 1.6f}}};
const Icon kView{20, {{"M10 3a7 7 0 1 0 0 14c1.3 0 1.7-1 1.1-1.9-.6-1 .1-2.1 1.3-2.1H14a3 3 0 0 0 3-3c0-3.9-3.1-7-7-7z", 1.6f}, {"M6.6 9v.1M9.6 6.4v.1M13 8v.1", 2}}};
const Icon kDock{20, {{"M4.5 4h11A1.5 1.5 0 0 1 17 5.5v9a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 3 14.5v-9A1.5 1.5 0 0 1 4.5 4z", 1.6f}, {"M3 12.2h14", 1.6f}, {"M4.2 13.6h11.6v1.4H4.2z", 0}}};
const Icon kMore{16, {{"M3.5 8h.01M8 8h.01M12.5 8h.01", 2.4f}}};
const Icon kClose{16, {{"M4 4l8 8M12 4l-8 8", 1.6f}}};

const std::vector<std::pair<const char*, const char*>> kColours = {
    {"track", "Source colour (track colour, white for the master)"}, {"heat", "Temperature heat map"},
    {"tri", "Three bands: bass red, mids green, treble blue"},       {"bass", "Bass heat: only bass glows hot"},
    {"fire", "Fire"}, {"ice", "Ice"}, {"spectral", "Purple spectral"}, {"white", "Mono white"}, {"rainbow", "Rainbow by frequency"},
    {"logo", "Fortuan blue and teal"}};
const std::vector<std::pair<const char*, const char*>> kDocks = {{"float", "Window that floats over everything"}, {"bottom", "Strip at bottom"},
    {"top", "Strip at top"}, {"left", "Strip on left"}, {"right", "Strip on right"}};
const std::vector<std::pair<const char*, const char*>> kRanges = {{"60", "Steady scale, 60 dB tall"}, {"72", "Steady scale, 72 dB tall"},
    {"96", "Steady scale, 96 dB tall"}, {"auto", "Slow automatic: follows the song over several seconds"}};

template <class L>
std::string pick(const L& list, const std::string& v, const char* otherwise) {
  for (auto& [k, l] : list) if (v == k) return v;
  return otherwise;
}

using Lut = std::array<SkColor, 256>;
Lut makeLut(const std::vector<std::pair<float, SkColor>>& st) {
  Lut o;
  for (int i = 0; i < 256; ++i) {
    const float v = i / 255.f;
    size_t k = 1;
    while (k < st.size() - 1 && v > st[k].first) ++k;
    const float t = std::clamp((v - st[k - 1].first) / (st[k].first - st[k - 1].first), 0.f, 1.f);
    o[(size_t)i] = mix(st[k].second, st[k - 1].second, t);
  }
  return o;
}
const Lut& lut(const std::string& cm, SkColor col) {
  static const std::map<std::string, Lut> named = {
      {"heat", makeLut({{0, 0xff1b2a6b}, {.22f, 0xff2f6bff}, {.45f, 0xff25d0c8}, {.65f, 0xffffd23f}, {.85f, 0xffff8a1f}, {1, 0xffff5f46}})},
      {"fire", makeLut({{0, 0xff1a0603}, {.3f, 0xff7a1608}, {.55f, 0xffe2420f}, {.78f, 0xffffa21f}, {1, 0xfffff2b0}})},
      {"ice", makeLut({{0, 0xff06122a}, {.35f, 0xff1f4fa8}, {.65f, 0xff3fb5e8}, {.85f, 0xffa8ecff}, {1, 0xffffffff}})},
      {"spectral", makeLut({{0, 0xff0b0420}, {.3f, 0xff3b0f73}, {.55f, 0xff8a2bd1}, {.78f, 0xffe04fd6}, {1, 0xffffd1f4}})},
      {"white", makeLut({{0, 0xff16181e}, {1, 0xfff2f4f8}})},
      {"logo", makeLut({{0, 0xff0d1a3a}, {.35f, 0xff4c8dff}, {.62f, 0xff4cc9f0}, {.85f, 0xff3ecf8e}, {1, 0xffdceaf8}})}};
  if (cm == "track") {
    static std::map<SkColor, Lut> tracks;
    auto it = tracks.find(col);
    if (it == tracks.end()) {
      if (tracks.size() > 80) tracks.clear();
      it = tracks.emplace(col, makeLut({{0, 0xff08090c}, {.6f, col}, {1, mix(SK_ColorWHITE, col, 0.6f)}})).first;
    }
    return it->second;
  }
  auto it = named.find(cm);
  return it != named.end() ? it->second : named.at("heat");
}
SkColor tri(float lo, float mi, float hi, float v) {  // bass red, mids green, treble blue
  const float m = std::max({lo, mi, hi, 1 / 7.f}), R = lo / m, G = mi / m, B = hi / m, br = .3f + .7f * v;
  auto q = [&](float f) { return (U8CPU)std::clamp((int)std::lround(f * br), 0, 255); };
  return SkColorSetRGB(q(R * 255 + G * 50), q(G * 215 + R * 35 + B * 25), q(B * 255 + G * 20));
}
SkColor rainbow(float pos, float v) {
  const float hh = (1 - pos) * 4.2f, x = 1 - std::fabs(std::fmod(hh, 2.f) - 1), k = (.25f + .75f * v) * 255;
  const float r = hh < 1 ? 1 : hh < 2 ? x : hh < 4 ? 0 : x, g = hh < 1 ? x : hh < 3 ? 1 : hh < 4 ? x : 0, b = hh < 2 ? 0 : hh < 3 ? x : 1;
  return SkColorSetRGB((U8CPU)(r * k), (U8CPU)(g * k), (U8CPU)(b * k));
}
// the colour of a level at a place of the frequency axis (0 = bass, 1 = treble)
SkColor posColor(const std::string& cm, float pos, float v, SkColor col) {
  if (cm == "rainbow") return rainbow(pos, v);
  if (cm == "tri") {
    const float lo = std::clamp(1 - pos / .42f, 0.f, 1.f), hi = std::clamp((pos - .5f) / .35f, 0.f, 1.f);
    return tri(lo, std::clamp(1 - lo - hi, 0.f, 1.f), hi, v);
  }
  if (cm == "bass") v *= pos < .3f ? 1 : .42f;
  return lut(cm, col)[(size_t)std::clamp((int)std::lround(v * 255), 0, 255)];
}
// the colour of a level of the whole sound, whose bands are b3
SkColor levelColor(const std::string& cm, float v, SkColor col, const std::array<float, 3>& b3) {
  v = std::clamp(v, 0.f, 1.f);
  if (cm == "white") return 0xffe8ecf4;
  if (cm == "track") return col;
  if (cm == "tri") return tri(b3[0], b3[1], b3[2], v);
  if (cm == "bass") v = b3[0] * .85f + v * .15f;
  return lut(cm, col)[(size_t)std::lround(v * 255)];
}

float pointHz(int i) { return 20 * std::pow(1000.f, i / float(kP - 1)); }
float hzPos(float hz) { return std::log(hz / 20) / std::log(1000.f); }
const std::array<float, kP>& tilt() {  // 4.5 dB per octave around 1 kHz, as the ear expects music to fall
  static const auto t = [] { std::array<float, kP> o; for (int i = 0; i < kP; ++i) o[(size_t)i] = 4.5f * std::log2(pointHz(i) / 1000); return o; }();
  return t;
}

void words(SkCanvas* c, const Ctx& x, const std::string& s, float px, float py, SkColor col, float size = 9) { textAt(c, x, s, px, py, size, col, true, size > 10); }
std::string fmt(const char* f, double v) { char t[32]; std::snprintf(t, sizeof t, f, v); return t; }
SkColor white(float a) { return SkColorSetARGB((U8CPU)std::lround(a * 255), 255, 255, 255); }

// a button of the title row: an icon or a word, drawn quietly until it is on
class HeadBtn : public Button {
 public:
  HeadBtn(std::string text, const Icon* ic, float w, std::string t, std::function<void()> f) : Button(std::move(text), std::move(f)), fIc(ic) {
    width(w);
    height(22);
    shrink(0);
    padding(0, 0);
    YGNodeStyleSetMinHeight(node(), 22);
    tip = std::move(t);
    fLabel->setHidden(true);
  }
  float quiet = 0.8f;
  static constexpr float kWordSize = 10.5f;
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect b = bounds();
    Lit lit(this, c, x);
    if (fOn) lit.lamp(b, x.th.accentFill);
    lit.ready();
    if (fOn || hovered()) c->drawRRect(ui::cornered(b, 6), fillP(fOn ? SkColorSetARGB(64, 76, 141, 255) : white(.1f)));
    if (fOn) lit.edge(b, ctlCorner(6), true);
    const SkColor ink = fOn ? 0xffbcd6ff : withAlpha(0xffdfe2ec, hovered() ? 1 : quiet);
    if (fIc) { drawIcon(c, *fIc, SkRect::MakeXYWH(b.centerX() - 7, b.centerY() - 7, 14, 14), ink); return; }
    SkFont f = x.text.inter(600, kWordSize);
    const std::string& s = fLabel->text();
    const float w = utf8::width(f, s);
    utf8::draw(c, s, b.centerX() - w / 2, b.centerY() + 3.8f, f, fillP(ink));
  }
  std::string describe() const override { return fIc ? tip : fLabel->text(); }

 private:
  const Icon* fIc;
};

class ModBtn : public HeadBtn {  // a module's switch; dragged over another one it takes its place
 public:
  // word > 0: its name in that width (the floating analyser's row), else its icon
  ModBtn(AnalyserView* v, const AnaModule& m, bool on, float word = 0)
      : HeadBtn(word > 0 ? m.name : "", word > 0 ? nullptr : &m.icon, word > 0 ? word : 22, std::string(m.name) + ": " + m.what + ". Click to show or hide, drag to change the order.", nullptr), fV(v), fId(m.id) {
    quiet = word > 0 ? 0.62f : 0.38f;
    setOn(on);
  }
  std::string describe() const override { return tip; }
  const std::string& module() const { return fId; }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.button != 0) return false;
    if (e.kind == PointerEvent::Down) { fDown = true; fMoved = false; fAt = p; return true; }
    if (e.kind == PointerEvent::Move && fDown) {
      if (std::hypot(p.x() - fAt.x(), p.y() - fAt.y()) >= 6) fMoved = true;
      return true;
    }
    if (e.kind == PointerEvent::Up && fDown) {
      fDown = false;
      if (!fMoved) { fV->toggleModule(fId); return true; }
      const float px = winRect().left() + p.x();
      for (auto& k : parent()->children()) {
        const SkRect r = k->winRect();
        if (px < r.left() || px >= r.right()) continue;
        for (auto& m : anaModules()) if (k.get() != this && k->describe().rfind(std::string(m.name) + ":", 0) == 0) { fV->moveModule(fId, m.id); return true; }
      }
      return true;
    }
    return false;
  }

 private:
  AnalyserView* fV;
  std::string fId;
  bool fDown = false, fMoved = false;
  SkPoint fAt{0, 0};
};

class Chip : public Button {  // a source: its colour and name; a click takes it out
 public:
  Chip(std::string text, SkColor col, std::function<void()> f) : Button(std::move(text), std::move(f)), fCol(col) {
    height(22);
    fLabel->setHidden(true);
    tip = "Click to remove from this overlay";
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect b = bounds();
    c->drawRRect(ui::cornered(SkRect::MakeXYWH(2, b.centerY() - 4, 8, 8), 2), fillP(fCol));
    c->save();
    c->clipRect(b);
    SkFont f = x.text.inter(600, 11);
    const std::string& s = fLabel->text();
    utf8::draw(c, s, 15, b.centerY() + 4, f, fillP(hovered() ? SK_ColorWHITE : 0xffdfe2ec));
    c->restore();
  }
  static float wide(const std::string& s) { return 19 + 6.4f * (float)s.size(); }
  static float wide(const TextKit& t, const std::string& s) { return 20 + std::ceil(utf8::width(t.inter(600, 11), s)); }

 private:
  SkColor fCol;
};

// a cheap soft shadow (three flat steps, no blur: the CPU rules), as a menu's
void softShadow(SkCanvas* c, const SkRect& r, float rad, float a, bool light) {
  for (int i = 3; i >= 1; --i)
    c->drawRRect(SkRRect::MakeRectXY(r.makeOffset(0, 1.f + i).makeOutset(i * 1.5f, i * 1.5f), rad + i * 1.5f, rad + i * 1.5f),
                 fillP(SkColorSetARGB((U8CPU)((light ? 14 : 30) * a), 0, 0, 0)));  // colour: a shadow
}

// The buttons of a floating analyser: a small bar of its own outside the picture. Away it is hidden, so a press there goes to
// what is behind. A press beside its buttons takes the analyser (AnalyserView::pointer).
class AnaRow : public View {
 public:
  AnaRow() { row().alignItems(1).gap(2).padding(0, 6); outset = 9; lightRoom = true; cursor = Cursor::Move; }
  float slide = 0;
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect b = bounds().makeOffset(0, slide);
    const float q = ctlCorner(8);
    softShadow(c, b, q, 1, x.th.light);
    c->drawRRect(SkRRect::MakeRectXY(b, q, q), fillP(x.th.flat ? x.th.panel : x.th.panel2));
    c->drawRRect(SkRRect::MakeRectXY(b.makeInset(.5f, .5f), q, q), lineP(ui::winEdge(x.th.line)));
  }
  std::string describe() const override { return "Analyser buttons"; }
};
}  // namespace

const std::vector<AnaModule>& anaModules() {
  static const std::vector<AnaModule> m = {
      {"spec", "Spectrum", "How loud each pitch is right now, bass on the left", {20, {{"M2 15c3 0 3-10 6-10s3 7 6 7 2-3 4-3", 1.6f}}}},
      {"sgram", "Spectrogram", "Pitch over time: bass at the bottom, the newest sound at the right", {20, {{"M3 16V4M7 16V7M11 16V5M15 16V9M3 16h14", 1.6f}}}},
      {"stereo", "Stereo", "Left against right: a vertical line is mono, a wide cloud is wide", {20, {{"M10 3l7 7-7 7-7-7zM10 3v14", 1.6f}}}},
      {"wave", "Wave", "Scrolling waveform with bar lines", {20, {{"M2 10h2l2-5 3 10 3-8 2 6 2-3h2", 1.6f}}}},
      {"loud", "Loudness", "Momentary, short-term and integrated loudness of the master", {20, {{"M5 17V7M9 17V3M13 17V9M17 17V12", 1.6f}}}},
      {"corr", "Phase", "How well left and right agree, the correlation: +1 is mono, 0 is wide, below 0 cancels in mono", {20, {{"M3 10h14M10 6v8M3 7v6M17 7v6", 1.6f}}}}};
  return m;
}
static const AnaModule& moduleOf(const std::string& id) {
  for (auto& m : anaModules()) if (id == m.id) return m;
  return anaModules()[0];
}

bool AnaState::on(const std::string& m) const { for (auto& [k, v] : mods) if (k == m) return v; return false; }
int AnaState::count() const { int n = 0; for (auto& m : mods) n += m.second; return n; }

// ============================================================================================ the sound data

void AnaSource::take(song::LiveSpectrum&& s, double now, double beat, bool playing) {
  float peak = 0;
  for (float v : s.col) peak = std::max(peak, std::fabs(v));
  if (peak > 1e-4f) act = now;
  if (now - act > kHoldOn) return;
  last = std::move(s);
  std::rotate(dots.begin(), dots.end() - 1, dots.end());
  dots[0] = {last.frames, last.scale};
  // correlation, eased; the lowest value of the last three seconds
  if (peak > 1e-4f) {
    if (!hasCorr) { corr = corrLo = last.corr; corrAt = now; hasCorr = true; }
    corr += (last.corr - corr) * 0.23f;
    if (corr < corrLo) { corrLo = corr; corrAt = now; } else if (now - corrAt > 3) corrLo += (corr - corrLo) * 0.07f;
  }
  // bass, mids, treble
  const int split[4] = {0, (int)(hzPos(600) * (kP - 1)), (int)(hzPos(2500) * (kP - 1)), kP};
  const float boost[3] = {1, 1.12f, 1.45f};
  for (int b = 0; b < 3; ++b) {
    float sum = 0, mx = 0;
    for (int i = split[b]; i < split[b + 1]; ++i) { const float v = std::clamp((last.db[(size_t)i] + 100) / 70, 0.f, 1.f); sum += v; mx = std::max(mx, v); }
    const float v = std::min(1.f, (sum / float(split[b + 1] - split[b]) + mx) / 2 * boost[b]);
    b3[(size_t)b] = v > b3[(size_t)b] ? v : b3[(size_t)b] * .8f + v * .2f;
  }
  // two spectrogram columns and three of the waveform per report: 60 and 90 a second
  for (int k = 0; k < 2; ++k, ++sgN) {
    uint8_t* to = &sg[size_t(sgN % kSg) * kRows];
    for (int r = 0; r < kRows; ++r) {
      const int i = 2 * r;
      const float raw = std::max(last.db[(size_t)i], last.db[(size_t)i + 1]);
      const float v = raw > kSilent ? std::pow(std::clamp((raw + tilt()[(size_t)i] - (kTop - 74)) / 70, 0.f, 1.f), 1.3f) : 0;
      to[r] = (uint8_t)std::lround(v * 255);
    }
  }
  int mark = 0, bar = 0;
  if (playing) {
    const int fb = (int)std::floor(beat);
    if (fb != lastBeat) { mark = fb % 4 == 0 ? 2 : 1; bar = fb / 4 + 1; }
    lastBeat = fb;
  }
  for (int k = 0; k < 3; ++k, ++waveN) wave[size_t(waveN % kWave)] = {last.col[2 * k], last.col[2 * k + 1], b3, uint8_t(k ? 0 : mark), bar};
}

// ============================================================================================ the open analysers

Analysers::~Analysers() { for (auto* v : fViews) v->fGone = true; }

std::string Analysers::name(const std::string& s) const {
  if (s == "@master") return "Master";
  std::string n = trackName ? trackName(s) : "";
  return n.empty() ? "Track" : n;
}
SkColor Analysers::color(const std::string& s) const { return s == "@master" || !trackColor ? 0xffe8ecf4 : trackColor(s); }

AnalyserView* Analysers::view(const std::string& id) const {
  for (auto* v : fViews) if (v->id() == id) return v;
  return nullptr;
}

static void allModules(AnaState& s) {  // every module once, unknown ones out; a new analyser shows the spectrum
  std::vector<std::pair<std::string, bool>> o;
  for (auto& [k, v] : s.mods) {
    bool known = false, had = false;
    for (auto& m : anaModules()) known |= k == m.id;
    for (auto& e : o) had |= e.first == k;
    if (known && !had) o.push_back({k, v});
  }
  for (auto& m : anaModules()) {
    bool had = false;
    for (auto& e : o) had |= e.first == m.id;
    if (!had) o.push_back({m.id, false});
  }
  s.mods = std::move(o);
  if (!s.count()) for (auto& m : s.mods) if (m.first == "spec") m.second = true;
}

SkPoint Analysers::home() const {
  Window* w = window ? window() : nullptr;
  return {w ? std::max(20.f, w->size().width() - 520) : 20, 90};
}

void Analysers::open(std::vector<std::string> src, bool self) {
  auto s = fLast ? fLast : std::make_shared<AnaState>();
  if (!fLast) { s->x = home().x(); s->y = home().y(); }
  fLast = nullptr;
  if (self) s->dock = "float";  // a strip that comes by itself would push the arrangement about
  s->src = std::move(src);
  allModules(*s);
  fList.push_back(std::move(s));
  fSelf = self;
  fFresh = !self;
  changed(true);
}

void Analysers::show() {
  if (fList.empty()) open({"@master"}, false);
  else byHand();
}

void Analysers::closeAll() {
  if (fList.empty()) return;
  fLast = fList[0];
  fList.clear();
  fSelf = false;
  changed(true);
}

void Analysers::toggle(const std::string& track) {
  if (!fList.empty()) { closeAll(); return; }
  std::vector<std::string> src{"@master"};
  if (!track.empty()) src.push_back(track);
  open(std::move(src), false);
}

void Analysers::showOf(const std::vector<std::string>& src) {
  if (src.empty()) return;
  if (fList.empty()) { open(src, false); return; }
  if (fList[0]->src == src && !fSelf) { closeAll(); return; }
  fList[0]->src = src;
  fSelf = false;
  changed(true);
}

void Analysers::come(const std::string& track) {
  std::vector<std::string> src{"@master"};
  if (track != src[0]) src.push_back(track);
  if (fList.empty()) { open(src, true); return; }
  if (!fSelf || fList[0]->src == src) return;  // the user's own: it stays as it is
  fList[0]->src = src;
  changed(true);
}
void Analysers::leave() { if (fSelf) closeAll(); }

void Analysers::close(const std::string& id) {
  for (auto& s : fList) if (s->id == id) fLast = s;
  fList.erase(std::remove_if(fList.begin(), fList.end(), [&](auto& s) { return s->id == id; }), fList.end());
  fSelf = false;
  changed(true);
}

void Analysers::setDock(AnaState& s, const std::string& where) {
  if (s.dock == where) return;
  if (where == "left" || where == "right")  // one at each side
    for (auto& o : fList) if (o.get() != &s && o->dock == where) o->dock = "float";
  s.dock = where;
  if (where != "float" && !s.dk1) {  // docked for the first time: every module, and heat colours (the master's own is plain white)
    s.dk1 = true;
    if (s.count() < 2) for (auto& m : s.mods) m.second = true;
    if (s.col == "track" && s.src[0] == "@master") s.col = "heat";
  }
  changed(true);
}

void Analysers::changed(bool rebuild) {
  save();
  if (!rebuild) return;
  fPlace = true;
  if (opened) opened();
  if (wakeUp) wakeUp();
}

void Analysers::save() {
  if (!onSave) return;
  using frame::Json;
  Json all = Json::array();
  for (auto& s : fList) {
    if (!s->pin && s->dock == "float") continue;
    Json o = Json::object(), src = Json::array(), mods = Json::array();
    for (auto& k : s->src) src.push(Json(k));
    for (auto& [k, v] : s->mods) { Json m = Json::array(); m.push(Json(k)); m.push(Json(v)); mods.push(std::move(m)); }
    o.set("id", Json(s->id)).set("x", Json((double)s->x)).set("y", Json((double)s->y)).set("w", Json((double)s->w)).set("h", Json((double)s->h));
    o.set("dh", Json((double)s->dh)).set("dw", Json((double)s->dw)).set("pin", Json(s->pin)).set("hold", Json(s->hold)).set("dk1", Json(s->dk1));
    o.set("dock", Json(s->dock)).set("col", Json(s->col)).set("rng", Json(s->rng)).set("src", std::move(src)).set("mods", std::move(mods));
    all.push(std::move(o));
  }
  onSave(all.dump());
}

void Analysers::restore(const std::string& text) {
  using frame::Json;
  bool ok = false;
  const Json all = Json::parse(text, &ok);
  if (!ok || all.type != Json::Arr) return;
  fList.clear();
  for (auto& o : all.a) {
    if (o.type != Json::Obj || fList.size() >= 8) continue;
    auto s = std::make_shared<AnaState>();
    auto flag = [&](const char* k, bool d) { auto* j = o.find(k); return j ? j->boolean(d) : d; };
    auto num = [&](const char* k, float d, float lo, float hi) { const double v = o.getNum(k, d); return std::isfinite(v) ? std::clamp((float)v, lo, hi) : d; };
    s->id = o.get("id", "main");
    bool twice = false;
    for (auto& e : fList) twice |= e->id == s->id;
    if (twice) continue;
    s->x = num("x", 20, -4000, 20000); s->y = num("y", 90, 0, 20000);
    s->w = num("w", 460, kMinW, 8000); s->h = num("h", 210, kMinH, 8000);
    s->dh = num("dh", 160, 70, 520); s->dw = num("dw", 250, 150, 700);
    s->pin = flag("pin", false); s->hold = flag("hold", true); s->dk1 = flag("dk1", false);
    s->dock = pick(kDocks, o.get("dock"), "float");
    s->col = pick(kColours, o.get("col"), "track");
    s->rng = pick(kRanges, o.get("rng"), "72");
    if (auto* j = o.find("src"); j && j->type == Json::Arr) { s->src.clear(); for (auto& k : j->a) if (!k.str().empty() && s->src.size() < 8) s->src.push_back(k.str()); }
    if (s->src.empty()) s->src = {"@master"};
    if (auto* j = o.find("mods"); j && j->type == Json::Arr) for (auto& m : j->a) if (m.type == Json::Arr && m.a.size() == 2) s->mods.push_back({m.a[0].str(), m.a[1].boolean()});
    allModules(*s);
    fList.push_back(std::move(s));
  }
  if (fList.empty() && fViews.empty()) return;  // nothing kept: the start stays without extra frames
  fPlace = true;
  if (opened) opened();
  if (wakeUp) wakeUp();
}

void Analysers::songChanged() {
  const std::vector<std::string> have = tracks ? tracks() : std::vector<std::string>{};
  bool any = false;
  for (auto& s : fList) {
    auto gone = [&](const std::string& k) { return k != "@master" && std::find(have.begin(), have.end(), k) == have.end(); };
    const size_t n = s->src.size();
    s->src.erase(std::remove_if(s->src.begin(), s->src.end(), gone), s->src.end());
    if (s->src.empty()) s->src = {"@master"};
    any |= s->src.size() != n;
  }
  fSrc.clear();
  fAsked.clear();
  if (!fList.empty()) changed(true);
  (void)any;
}

// the views again from the states: docked ones into the strips around the arrangement, the others as layers
void Analysers::place() {
  Window* w = window ? window() : nullptr;
  if (!w) return;
  fPlace = false;
  std::vector<AnaState*> stands;
  for (auto* v : std::vector<AnalyserView*>(fViews)) {
    // a floating one that goes on floating stays the same view, so its row does not blink when a source comes or goes
    if (v->fDock == "float" && v->floating() && std::find(fList.begin(), fList.end(), v->fKeep) != fList.end()) { stands.push_back(v->fKeep.get()); v->again(); continue; }
    fViews.erase(std::remove(fViews.begin(), fViews.end(), v), fViews.end());
    v->fGone = true;
    if (v->parent()) v->parent()->removeChild(v);
    else w->closeLayer(v);
  }
  for (auto& s : fList) {
    if (std::find(stands.begin(), stands.end(), s.get()) != stands.end()) continue;
    View* to = s->dock == "top" ? top : s->dock == "bottom" ? bottom : s->dock == "left" ? left : s->dock == "right" ? right : nullptr;
    auto v = std::make_unique<AnalyserView>(*this, s);
    AnalyserView* a = v.get();
    fViews.push_back(a);
    if (to) to->addChild(std::move(v));
    else {
      w->openLayer(std::move(v), {s->x, s->y}, false, false);
      w->watchPointer(a);
      if (fFresh) a->comeOut(kFirst);
    }
  }
  fFresh = false;
  for (auto it = fSrc.begin(); it != fSrc.end();) {  // sources nobody shows
    bool used = false;
    for (auto& s : fList) used |= std::find(s->src.begin(), s->src.end(), it->first) != s->src.end();
    used |= (onVisual || fMini) && it->first == "@master";
    it = used ? std::next(it) : fSrc.erase(it);
  }
}

void Analysers::ask(double now) {
  std::string ids;
  std::vector<std::string> had;
  if (onMaster || onVisual || fMini) { had.push_back("@master"); ids = "@master"; }
  for (auto& s : fList)
    for (auto& k : s->src)
      if (std::find(had.begin(), had.end(), k) == had.end() && had.size() < 8) { had.push_back(k); ids += (ids.empty() ? "" : ",") + k; }
  if (ids == fAsked && (ids.empty() || now - fAskAt < 1.5)) return;  // the engine forgets a list nobody asks for again
  if (song::Engine* e = engine ? engine() : nullptr) { e->showSpectra(ids); fAsked = ids; fAskAt = now; }
}

bool Analysers::sounding(const std::string& src, double now) const {
  auto it = fSrc.find(src);
  return it != fSrc.end() && now - it->second.act < kHoldOn;
}

bool Analysers::step(double now, double beat, bool playing) {
  if (fPlace) place();
  fMini = wantsMini();
  if (fList.empty() && fAsked.empty() && !onMaster && !onVisual && !fMini) return false;
  ask(now);
  std::vector<song::LiveSpectrum> in;
  song::Engine* e = engine ? engine() : nullptr;
  const bool any = e && e->spectra(in), got = any && (!fList.empty() || onVisual || fMini);
  if (any && onMaster) for (auto& s : in) if (s.id == "@master") onMaster(s);
  if (got)
    for (auto& s : in) {
      const bool also = onVisual && s.id == "@master";
      bool used = also || (fMini && s.id == "@master");
      for (auto& l : fList) used |= std::find(l->src.begin(), l->src.end(), s.id) != l->src.end();
      if (!used) continue;
      AnaSource& to = source(s.id);
      to.take(std::move(s), now, beat, playing);
      if (also && now - to.act < kHoldOn) onVisual(to.last, now);
    }
  bool active = false;
  for (auto& [k, s] : fSrc) active |= now - s.act < kHoldOn;
  if ((got && active) || active != fWasActive) {
    for (auto* v : fViews) v->report(std::clamp(now - fNow, 0.0, 0.1));
    if (onMini && fMini) onMini();
  }
  if (got) fNow = now;
  fWasActive = active;
  return active;
}

// ============================================================================================ scrolling pictures

void RingPicture::paint(SkCanvas* c, const SkRect& r, uint64_t have, int keep, const std::string& key, const Draw& cols) {
  const int N = std::min(keep, std::max(8, (int)std::ceil(r.width())));
  const float k = std::max(0.25f, c->getLocalToDeviceAs3x3().getScaleX());
  const int W = (int)std::ceil(N * k), H = std::max(1, (int)std::ceil(r.height() * k));
  if (!fSurf || fKey != key || fSurf->width() != W || fSurf->height() != H || fAt > have) {
    if (!fSurf || fSurf->width() != W || fSurf->height() != H) {
      const SkImageInfo ii = SkImageInfo::MakeN32Premul(W, H);
      fSurf = c->makeSurface(ii);
      if (!fSurf) fSurf = SkSurfaces::Raster(ii);
      if (!fSurf) return;
    }
    fSurf->getCanvas()->clear(SK_ColorTRANSPARENT);
    fKey = key;
    fAt = 0;
  }
  if (fAt + (uint64_t)N < have) fAt = have - (uint64_t)N;
  SkCanvas* rc = fSurf->getCanvas();
  while (fAt < have) {
    const int at = int(fAt % (uint64_t)N), n = (int)std::min<uint64_t>(have - fAt, uint64_t(N - at));
    SkPaint clr;
    clr.setBlendMode(SkBlendMode::kClear);
    rc->drawRect(SkRect::MakeLTRB(std::round(at * k), 0, std::round((at + n) * k), (float)H), clr);
    cols(rc, fAt, n, at * k, k, (float)H);
    fAt += (uint64_t)n;
    drawnColumns += (uint64_t)n;
  }
  const sk_sp<SkImage> img = fSurf->makeImageSnapshot();
  const float cut = float(have % (uint64_t)N), x0 = r.right() - N;  // the newest column is left of the cut
  const SkSamplingOptions smp(SkFilterMode::kLinear);
  auto part = [&](float a, float b, float to) {
    if (b > a) c->drawImageRect(img, SkRect::MakeLTRB(a * k, 0, b * k, (float)H), SkRect::MakeXYWH(to, r.top(), b - a, r.height()), smp, nullptr, SkCanvas::kStrict_SrcRectConstraint);
  };
  part(cut, (float)N, x0);
  part(0, cut, r.right() - cut);
}

// ============================================================================================ one analyser

AnalyserView::AnalyserView(Analysers& a, std::shared_ptr<AnaState> st) : fA(a), fKeep(std::move(st)), fS(*fKeep), fId(fS.id), fDock(fS.dock) {
  AnaState& s = fS;
  clips = true;
  if (floating()) {
    width(s.w); height(s.h);
    stays = true;  // Escape: see key()
    screen = true;  // it lies half see-through over anything: dark also in a light theme, or its writing could not be read
    setGlass(glassIdOf("Analyser"));
    cursor = Cursor::Move;
  }
  else if (s.dock == "top" || s.dock == "bottom") height(s.dh);
  else { width(s.dw); grow(); }
  shrink(0);
  outset = 0;
  build();
}
AnalyserView::~AnalyserView() { if (!fGone) fA.fViews.erase(std::remove(fA.fViews.begin(), fA.fViews.end(), this), fA.fViews.end()); }

void AnalyserView::take(const std::string& src, bool in) {
  auto it = std::find(fS.src.begin(), fS.src.end(), src);
  if (in == (it != fS.src.end()) || (!in && fS.src.size() < 2) || (in && fS.src.size() >= 8)) return;
  if (in) fS.src.push_back(src); else fS.src.erase(it);
  fPeak.clear();
  fA.byHand();
  fA.changed(true);
}

void AnalyserView::build() {
  ear = fRow = fHead = nullptr;
  clearChildren();
  if (floating()) { buildRow(); return; }
  auto closeIt = [this] { fA.close(fId); };
  const bool side = fS.dock == "left" || fS.dock == "right";
  fHead = add<View>();
  fHead->row().alignItems(1).gap(1).padding(3, 6);
  if (side) fHead->wrap();
  else fHead->height(kHead);
  View* names = fHead->add<View>();
  names->row().alignItems(1).gap(6);
  names->clips = true;
  if (side) names->widthPct(100);
  else names->grow().shrink(1);
  names->minWidth(0);
  for (auto& k : fS.src) {
    const std::string n = fA.name(k);
    names->add<Chip>(n, fA.color(k), [this, k] { take(k, false); })->width(Chip::wide(n)).shrink(0);
  }
  for (auto& [k, on] : fS.mods) fHead->add<ModBtn>(this, moduleOf(k), on);
  auto btn = [&](const char* text, const Icon* ic, float w, const char* t, std::function<void()> f) { return fHead->add<HeadBtn>(text, ic, w, t, std::move(f)); };
  auto menuAt = [this](HeadBtn* const* b, std::vector<MenuItem> items) { const SkRect r = (*b)->winRect(); openMenu(*window(), std::move(items), {r.left(), r.bottom() + 3}); };
  auto menuBtn = [&](const Icon* ic, const char* t, std::vector<MenuItem> (AnalyserView::*items)()) {
    auto at = std::make_shared<HeadBtn*>(nullptr);
    *at = btn("", ic, 24, t, [this, at, menuAt, items] { menuAt(at.get(), (this->*items)()); });
  };
  menuBtn(&kAdd, "Compare: add another source to spectrum", &AnalyserView::addMenu);
  btn("Peak", nullptr, 36, "Peak line on spectrum", [this] { fS.hold = !fS.hold; fPeak.clear(); fA.changed(false); fBuild = true; animate(); })->setOn(fS.hold);
  menuBtn(&kView, "Colours and spectrum height", &AnalyserView::viewMenu);
  menuBtn(&kDock, "Where the analyser sits: a floating window, or a strip along one side", &AnalyserView::dockMenu);
  btn("", &kClose, 24, "Close", closeIt);
}

// ---- the floating one's row: the sources, the pictures as words, more, close
void AnalyserView::buildRow() {
  Window* w = window() ? window() : fA.window ? fA.window() : nullptr;
  if (!w) return;
  constexpr float kPad = 6, kGap = 2, kBtn = 24;
  const TextKit& t = w->text();
  auto* r = add<AnaRow>();
  fRow = ear = r;
  YGNodeStyleSetPositionType(r->node(), YGPositionTypeAbsolute);
  r->height(kRowH);
  std::vector<float> chips;
  float names = 0, rest = 2 * kPad + 2 * kBtn + kGap + 9 + kGap;
  for (auto& k : fS.src) { chips.push_back(std::min(130.f, Chip::wide(t, fA.name(k)))); names += chips.back() + kGap; }
  std::vector<float> words;
  for (auto& m : fS.mods) {
    words.push_back(std::ceil(utf8::width(t.inter(600, HeadBtn::kWordSize), std::string(moduleOf(m.first).name))) + 14);
    rest += words.back() + kGap;
  }
  const float most = w->size().width() - 8;  // too many names for the window: they get shorter, their colours stay
  if (names + rest > most) {
    const float k = std::max(0.f, (most - rest) / names);
    names = 0;
    for (float& c : chips) { c = std::max(14.f, std::floor(c * k)); names += c + kGap; }
  }
  for (size_t i = 0; i < fS.src.size(); ++i) {
    const std::string k = fS.src[i];
    auto* ch = r->add<Chip>(fA.name(k), fA.color(k), [this, k] { take(k, false); });
    ch->width(chips[i]).shrink(0);
    if (fS.src.size() < 2) { ch->tip = "The only source: the menu with the three dots adds others"; ch->cursor = Cursor::None; }
  }
  auto* gap = r->add<View>();
  gap->width(9).height(1).shrink(0);
  for (size_t i = 0; i < fS.mods.size(); ++i) r->add<ModBtn>(this, moduleOf(fS.mods[i].first), fS.mods[i].second, words[i]);
  auto at = std::make_shared<HeadBtn*>(nullptr);
  *at = r->add<HeadBtn>("", &kMore, kBtn, "More: peak line, compare, colours, where it sits", [this, at] {
    const SkRect b = (*at)->winRect();
    openMenu(*window(), moreMenu(), {b.left(), b.bottom() + 3});
  });
  r->add<HeadBtn>("", &kClose, kBtn, "Close", [this] { fA.close(fId); });
  fRowW = names + rest;
  r->width(fRowW);
  fRowFor = SkRect::MakeEmpty();
  if (window()) placeRow(winRect().isEmpty() ? SkRect::MakeXYWH(fS.x, fS.y, fS.w, fS.h) : winRect());
  setShow(fShow);
}

void AnalyserView::placeRow(const SkRect& at) {
  if (!fRow || !window() || at == fRowFor) return;
  fRowFor = at;
  const SkSize S = window()->size();
  const float k = fitScale(), over = -(kRowH + kRowGap);
  fRowUnder = at.top() + over * k < 2;
  float y = fRowUnder ? at.height() / k + kRowGap : over;
  if (fRowUnder && at.bottom() + (kRowH + kRowGap) * k > S.height()) y = kRowGap;  // as tall as the window: over the picture
  const float x = (std::clamp(at.left(), 4.f, std::max(4.f, S.width() - 4 - fRowW * k)) - at.left()) / k;
  YGNodeStyleSetPosition(fRow->node(), YGEdgeLeft, x);
  YGNodeStyleSetPosition(fRow->node(), YGEdgeTop, y);
  setShow(fShow);
  relayout();
}

void AnalyserView::again() {
  width(fS.w); height(fS.h);
  build();
  if (Window* w = window()) {
    const SkRect r = winRect();
    if (std::fabs(r.left() - fS.x) > .5f || std::fabs(r.top() - fS.y) > .5f) w->placeLayer(this, {fS.x, fS.y});
  }
  relayout();
  invalidate();
}

// ---- the row comes when the pointer is on the picture or close to it, and goes a moment after it has left, as the
// keyboard piano's (keyboard/key_piano.cpp). The picture stands still; while it slides nothing is laid out.
bool AnalyserView::nearIt(SkPoint p) const {
  SkRect r = winRect();
  if (fWant > 0 && fRow) {  // the way up to the buttons never leaves it
    const float k = fitScale();
    const SkRect f = fRow->frame();
    r.join(SkRect::MakeXYWH(r.left() + f.left() * k, r.top() + f.top() * k, f.width() * k, f.height() * k));
  }
  if (!r.makeOutset(kNear, kNear).contains(p.x(), p.y())) return false;
  const View* at = window()->viewAt(p);  // a menu, a dialog or another window lies over it here: the pointer is on that
  while (at && at->parent()) at = at->parent();
  return !at || at == this || at == window()->root();
}

bool AnalyserView::inUse() const {
  const View* v = window()->captured();
  while (v && v != this) v = v->parent();
  return v != nullptr;
}

void AnalyserView::pointerAt(SkPoint p) {
  if (!floating() || !window() || winRect().isEmpty()) return;
  if (fShow > 0 && fDrag == None) placeRow(winRect());  // it was moved by its edge, or the window got another size
  const bool other = window()->captured() && !inUse();  // something else is being dragged past it
  if (inUse() || (nearIt(p) && !(other && fWant <= 0))) { fAwayAt = -1; open(true); return; }
  if (fWant > 0 && fAwayAt < 0) { fAwayAt = now() + kStay; wakeAt(fAwayAt); }
}

void AnalyserView::wake(double t) {
  if (fAwayAt < 0 || t < fAwayAt - .01 || !window()) return;
  if (nearIt(window()->pointerPos())) { fAwayAt = -1; return; }
  if (inUse() || window()->menuOpen(this)) { fAwayAt = t + kStay; wakeAt(fAwayAt); return; }
  fAwayAt = -1;
  open(false);
}

void AnalyserView::comeOut(double sec) {
  if (!floating() || !window()) return;
  placeRow(SkRect::MakeXYWH(fS.x, fS.y, fS.w, fS.h));
  fRowFor = SkRect::MakeEmpty();  // the layer may stand a little elsewhere: looked at again when the pointer moves
  fWant = 1;
  setShow(1);
  fAwayAt = now() + sec;
  wakeAt(fAwayAt);
}

void AnalyserView::open(bool out) {
  if (fWant == (out ? 1 : 0)) return;
  fWant = out ? 1 : 0;
  if (out) placeRow(winRect());
  if (Tween::instant) { setShow(fWant); return; }
  fLast = now();
  animate();  // only while it slides (docs/perf/cpu-rules.md)
}

void AnalyserView::setShow(float v) {
  if (!fRow) { fShow = v; return; }
  invalidate();  // with the room it took until now
  fShow = v;
  const float e = eased();
  auto* r = static_cast<AnaRow*>(fRow);
  r->setHidden(v <= 0);
  r->alpha = e;
  r->slide = (1 - e) * (fRowUnder ? -8 : 8);
  r->scrollOff = {0, r->slide};
  const float x = YGNodeStyleGetPosition(r->node(), YGEdgeLeft).value;
  outset = v <= 0 ? 0 : std::max({12.f, kRowH + kRowGap + 10, x + fRowW - fS.w + 10, -x + 10});
  invalidate();
}

void AnalyserView::stilled() { fWant = 0; fAwayAt = -1; setShow(0); }

bool AnalyserView::tick(double t) {
  if (fBuild) { fBuild = false; build(); invalidate(); }  // made again outside its own buttons' clicks
  if (fShow == fWant) return false;
  const float step = float(std::clamp(t - fLast, 0., .05) / kSlide);
  fLast = t;
  setShow(fWant > fShow ? std::min(fWant, fShow + step) : std::max(fWant, fShow - step));
  return fShow != fWant;
}

bool AnalyserView::key(const KeyEvent& e) {
  if (!e.down || e.key != Key::Escape || !floating() || fA.byItself()) return false;  // one that came by itself takes no key from the EQ
  fA.close(fId);
  return true;
}

SkRect AnalyserView::body() const {
  SkRect b = bounds();
  if (fHead) b.fTop = fHead->frame().bottom();
  return b;
}

std::vector<std::pair<std::string, SkRect>> AnalyserView::layout() const {
  std::vector<std::pair<std::string, SkRect>> o;
  const SkRect b = body();
  const bool col = column();
  const float all = col ? b.height() : b.width(), across = col ? b.width() : b.height();
  std::vector<float> size;
  float fixed = 0;
  int open = 0;
  const bool one = fS.count() < 2;
  for (auto& [k, on] : fS.mods) {
    if (!on) continue;
    float s = 0;  // 0 = shares what is left
    if (!one) s = k == "stereo" ? std::min(across, all * .32f) : k == "loud" ? (col ? 122.f : 158.f) : k == "corr" ? (col ? 42.f : 66.f) : 0;
    o.push_back({k, SkRect::MakeEmpty()});
    size.push_back(s);
    fixed += s;
    open += s == 0;
  }
  const float scale = fixed > 0 && (!open || fixed > all * .8f) ? (open ? all * .8f : all) / fixed : 1;
  const float share = open ? std::max(0.f, all - fixed * scale) / open : 0;
  float at = 0;
  for (size_t i = 0; i < o.size(); ++i) {
    const float s = size[i] > 0 ? size[i] * scale : share;
    o[i].second = col ? SkRect::MakeLTRB(b.left(), std::round(b.top() + at), b.right(), std::round(b.top() + at + s))
                      : SkRect::MakeLTRB(std::round(b.left() + at), b.top(), std::round(b.left() + at + s), b.bottom());
    at += s;
  }
  return o;
}
SkRect AnalyserView::moduleRect(const std::string& m) const {
  for (auto& [k, r] : layout()) if (k == m) return r;
  return SkRect::MakeEmpty();
}

void AnalyserView::report(double dt) {
  fActive = false;
  float top = -200;
  for (auto& k : fS.src) {
    AnaSource& s = fA.source(k);
    if (window() && window()->now() - s.act >= kHoldOn) continue;
    fActive = true;
    if ((int)s.last.db.size() != kP) continue;
    auto& pk = fPeak[k];
    if ((int)pk.size() != kP) pk.assign((size_t)kP, -300);
    const float rng = fS.rng == "auto" ? 72 : std::strtof(fS.rng.c_str(), nullptr);
    const float fall = 21 * (float)dt * rng / std::max(40.f, moduleRect("spec").height());  // 21 points a second
    for (int i = 0; i < kP; ++i) {
      const float raw = s.last.db[(size_t)i], v = raw > kSilent ? raw + tilt()[(size_t)i] : -300;
      pk[(size_t)i] = std::max(pk[(size_t)i] - fall, v);
      top = std::max(top, v);
    }
  }
  if (!fActive) fPeak.clear();
  if (fS.rng == "auto" && top > -150) {  // up quickly, down only after six quiet seconds
    const float want = std::ceil((top + 6) / 6) * 6, d = (float)dt;
    if (fTop < -900) fTop = want;
    if (want > fTop) { fTop += (want - fTop) * std::min(1.f, d * 1.5f); fLow = 0; }
    else if (want < fTop - 6) { fLow += d; if (fLow > 6) fTop -= d * 1.5f; }
    else fLow = 0;
  }
  const float room = std::exchange(outset, 0.f);  // only the picture changed, not the row beside it
  invalidate(body());
  outset = room;
}

void AnalyserView::toggleModule(const std::string& k) {
  fA.byHand();
  for (auto& m : fS.mods) {
    if (m.first != k) continue;
    if (m.second && fS.count() < 2) { if (window()) window()->notify("One module always stays on."); return; }
    m.second = !m.second;
  }
  fA.changed(false);
  fBuild = true;
  animate();
}
void AnalyserView::moveModule(const std::string& k, const std::string& to) {
  auto at = [&](const std::string& n) { return std::find_if(fS.mods.begin(), fS.mods.end(), [&](auto& m) { return m.first == n; }) - fS.mods.begin(); };
  const auto i = at(k), j = at(to), n = (decltype(i))fS.mods.size();
  if (i == n || j == n || i == j) return;
  fA.byHand();
  auto it = fS.mods[(size_t)i];
  fS.mods.erase(fS.mods.begin() + i);
  fS.mods.insert(fS.mods.begin() + j, it);
  fA.changed(false);
  fBuild = true;
  animate();
}

// ---- menus

static MenuItem title(const char* t) { MenuItem m; m.label = t; m.disabled = true; return m; }
static MenuItem line() { MenuItem m; m.label = "-"; return m; }
static MenuItem choice(std::string t, bool on, std::function<void()> f) { MenuItem m; m.label = std::move(t); m.check = true; m.checked = on; m.run = std::move(f); return m; }

std::vector<MenuItem> AnalyserView::viewMenu() {
  std::vector<MenuItem> o{title("Colours")};
  for (auto& [k, l] : kColours) o.push_back(choice(l, fS.col == k, [this, k = std::string(k)] { fS.col = k; fA.byHand(); fA.changed(false); invalidate(); }));
  o.push_back(line());
  o.push_back(title("Spectrum height"));
  for (auto& [k, l] : kRanges) o.push_back(choice(l, fS.rng == k, [this, k = std::string(k)] { fS.rng = k; fA.byHand(); fTop = -1000; fPeak.clear(); fA.changed(false); invalidate(); }));
  return o;
}
std::vector<MenuItem> AnalyserView::dockMenu() {
  std::vector<MenuItem> o{title("Where analyser sits")};
  for (auto& [k, l] : kDocks) o.push_back(choice(l, fS.dock == k, [this, k = std::string(k)] { fA.byHand(); fA.setDock(fS, k); }));
  return o;
}
std::vector<MenuItem> AnalyserView::addMenu() {
  std::vector<MenuItem> o{title("Compare with")};
  std::vector<std::string> ids{"@master"};
  if (fA.tracks) for (auto& t : fA.tracks()) ids.push_back(t);
  for (auto& k : ids) {
    if (std::find(fS.src.begin(), fS.src.end(), k) != fS.src.end()) continue;
    MenuItem m;
    m.label = fA.name(k);
    m.disabled = fS.src.size() >= 8;
    m.run = [this, k] { take(k, true); };
    o.push_back(std::move(m));
  }
  return o;
}
std::vector<MenuItem> AnalyserView::moreMenu() {
  std::vector<MenuItem> o;
  o.push_back(choice("Peak line on spectrum", fS.hold, [this] { fS.hold = !fS.hold; fPeak.clear(); fA.byHand(); fA.changed(false); invalidate(); }));
  MenuItem c; c.label = "Compare with"; c.kids = addMenu(); c.kids.erase(c.kids.begin()); c.disabled = c.kids.empty();
  MenuItem v; v.label = "Colours and spectrum height"; v.kids = viewMenu();
  MenuItem d; d.label = "Where analyser sits"; d.kids = dockMenu(); d.kids.erase(d.kids.begin());
  MenuItem r; r.label = "Start loudness measurement again"; r.run = [this] { fA.loud.reset(); };
  for (MenuItem* m : {&c, &v, &d}) o.push_back(std::move(*m));
  if (fS.on("loud")) o.push_back(std::move(r));
  o.push_back(line());
  o.push_back(choice("Opens again next time", fS.pin, [this] { fS.pin = !fS.pin; fA.byHand(); fA.changed(false); }));
  if (floating() && window()) {
    const SkPoint home = fA.home();
    const SkRect at = winRect();
    MenuItem b;
    b.label = "Back to its first place";
    b.disabled = std::fabs(at.left() - home.x()) < 1 && std::fabs(at.top() - home.y()) < 1;
    b.run = [this, home] {
      fA.byHand();
      fS.x = home.x(); fS.y = home.y();
      if (Window* w = window()) { w->homeLayer(this); w->standLayer(this, home, false); }
      placeRow(SkRect::MakeXYWH(fS.x, fS.y, fS.w, fS.h));
      fA.changed(false);
    };
    o.push_back(std::move(b));
  }
  MenuItem x; x.label = "Close analyser"; x.run = [this] { fA.close(fId); };
  o.push_back(std::move(x));
  return o;
}
std::vector<MenuItem> AnalyserView::menu() {  // a right-click: the pictures too
  std::vector<MenuItem> o{title("Pictures")};
  for (auto& [k, on] : fS.mods) o.push_back(choice(moduleOf(k).name, on, [this, k = k] { toggleModule(k); }));
  o.push_back(line());
  for (auto& m : moreMenu()) o.push_back(std::move(m));
  return o;
}

// ---- mouse

SkRect AnalyserView::sizer() const {
  const SkRect b = bounds();
  if (floating()) return fWant > 0 ? SkRect::MakeLTRB(b.right() - 16, b.bottom() - 16, b.right(), b.bottom()) : SkRect::MakeEmpty();
  if (fS.dock == "bottom") return SkRect::MakeLTRB(0, 0, b.right(), 5);
  if (fS.dock == "top") return SkRect::MakeLTRB(0, b.bottom() - 5, b.right(), b.bottom());
  if (fS.dock == "left") return SkRect::MakeLTRB(b.right() - 5, 0, b.right(), b.bottom());
  return SkRect::MakeLTRB(0, 0, 5, b.bottom());
}

Cursor AnalyserView::cursorAt(SkPoint p, uint32_t) const {
  if (!sizer().contains(p.x(), p.y())) return floating() ? Cursor::Move : Cursor::None;
  return !floating() && (fS.dock == "top" || fS.dock == "bottom") ? Cursor::SizeV : Cursor::SizeH;
}
std::string AnalyserView::hintAt(SkPoint p) const {
  if (floating()) return sizer().contains(p.x(), p.y()) ? "Drag: size of analyser" : "Drag: move the analyser \u00B7 Right-click: its menu";
  return {};
}

bool AnalyserView::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind == PointerEvent::Down) fA.byHand();  // from here on it is the user's: it does not leave with an EQ
  if (e.button == 1) {
    if (e.kind == PointerEvent::Up && (floating() || bounds().contains(p.x(), p.y()))) { const SkRect r = winRect(); openMenu(*window(), menu(), {r.left() + p.x(), r.top() + p.y()}); }
    return true;
  }
  const SkRect r = winRect();
  const SkPoint at{r.left() + p.x(), r.top() + p.y()};
  if (e.kind == PointerEvent::Down && e.button == 0) {
    fGrab = at;
    fDrag = None;
    fMoved = false;
    if (sizer().contains(p.x(), p.y())) { fDrag = Size; fFrom = r; return true; }
    if (floating()) { fDrag = MoveIt; fFrom = r; return true; }  // any place of it (the pictures change places by their words)
    if (fS.count() > 1)
      for (auto& [k, m] : layout())
        if (SkRect::MakeLTRB(m.left(), m.top(), m.right(), m.top() + 15).contains(p.x(), p.y())) { fDrag = Module; fDragMod = k; return true; }
    return true;
  }
  if (e.kind == PointerEvent::Move && fDrag != None) {
    const float dx = at.x() - fGrab.x(), dy = at.y() - fGrab.y();
    if (fDrag == MoveIt) {
      if (!fMoved && dx * dx + dy * dy < 9) return true;  // a click is not a move
      fMoved = true;
      const SkSize S = window()->size();  // a piece of it stays on the screen
      const SkPoint to{std::clamp(fFrom.left() + dx, std::min(4.f, 90 - r.width()), std::max(4.f, S.width() - 90)), std::clamp(fFrom.top() + dy, 4.f, std::max(4.f, S.height() - 40))};
      window()->placeLayer(this, to, true);
      placeRow(SkRect::MakeXYWH(to.x(), to.y(), r.width(), r.height()));
    } else if (fDrag == Size) {
      if (floating()) { fS.w = std::max(kMinW, fFrom.width() + dx); fS.h = std::max(kMinH, fFrom.height() + dy); width(fS.w); height(fS.h); }
      else if (fS.dock == "top" || fS.dock == "bottom") { fS.dh = std::clamp(fFrom.height() + (fS.dock == "top" ? dy : -dy), 70.f, 520.f); height(fS.dh); }
      else { fS.dw = std::clamp(fFrom.width() + (fS.dock == "left" ? dx : -dx), 150.f, 700.f); width(fS.dw); }
      if (floating()) placeRow(SkRect::MakeXYWH(r.left(), r.top(), fS.w, fS.h));
      relayout();
      invalidate();
    } else {
      for (auto& [k, m] : layout())
        if (k != fDragMod && (column() ? p.y() >= m.top() && p.y() < m.bottom() : p.x() >= m.left() && p.x() < m.right())) { moveModule(fDragMod, k); break; }
      invalidate(body());
    }
    return true;
  }
  if (e.kind == PointerEvent::Up && fDrag != None) {
    if ((fDrag == MoveIt && fMoved) || (fDrag == Size && floating())) {
      window()->layoutNow();  // where the last move put it
      const SkRect n = winRect();
      fS.x = n.left(); fS.y = n.top();
      window()->places["Analyser"] = {fS.x, fS.y};
      if (window()->onPlaced) window()->onPlaced();
    }
    fDrag = None;
    fA.changed(false);
    return true;
  }
  return false;
}

// ---- drawing

static SkRRect winRound(const SkRect& r) { return SkRRect::MakeRectXY(r, ui::winCorner(12), ui::winCorner(12)); }

void AnalyserView::covers(std::vector<SkRRect>& out) const {
  const SkRect w = winRect();
  out.push_back(floating() ? winRound(w) : SkRRect::MakeRect(w));
}

SkColor AnalyserView::scale(float a) const { return white(a * (floating() ? eased() : 1)); }

void AnalyserView::paint(SkCanvas* c, const Ctx& x) {
  const SkRect b = bounds();
  const bool fl = floating();
  const float e = eased();
  if (fl) {  // half see-through while the pointer is away, nearly solid with an edge and a shadow while it is there
    if (e > 0 && !ui::glassBody) {
      c->save();
      c->clipRRect(winRound(b), SkClipOp::kDifference, true);  // the shadow lies around it, not under what one sees through
      softShadow(c, b, ui::winCorner(12), e, x.th.light);
      c->restore();
    }
    if (!ui::glassBody) c->drawRRect(winRound(b), fillP(withAlpha(ui::wellGround(0xff0a0b10), kRest + (kSolid - kRest) * e)));  // else its ground is the glass
  } else {
    c->drawRect(b, fillP(ui::wellGround(0xff0a0b10)));
    if (fHead) {
      const float h = fHead->frame().bottom();
      c->drawRect(SkRect::MakeWH(b.width(), h), fillP(white(.035f)));
      c->drawRect(SkRect::MakeXYWH(0, h - 1, b.width(), 1), fillP(white(.07f)));
    }
  }
  const SkRect bd = body();
  if (c->quickReject(bd)) return;
  ++frames;
  c->save();
  if (fl) c->clipRRect(winRound(b), true);
  const auto mods = layout();
  const bool many = mods.size() > 1;
  for (auto& [k, r] : mods) {
    SkRect in = r;
    if (many) {
      if (r.left() > bd.left()) { c->drawRect(SkRect::MakeXYWH(r.left(), r.top(), 1, r.height()), fillP(scale(.09f))); in.fLeft += 1; }
      if (r.top() > bd.top()) c->drawRect(SkRect::MakeXYWH(r.left(), r.top(), r.width(), 1), fillP(scale(.09f)));
      in.fTop += 15;
    }
    fClear = fl && r.left() <= bd.left() && r.top() <= bd.top() ? (many ? 8 : 24) : 0;  // under the names of the sources
    if (fClear > 0 && k == "loud") in.fTop += fClear;
    if (in.width() < 6 || in.height() < 6) continue;
    c->save();
    c->clipRect(r);
    if (many) {
      const std::string n = moduleOf(k).name;
      SkFont f = x.text.inter(600, k == "corr" ? 9.f : 9.5f);
      const float w = utf8::width(f, n);
      const float at = k == "corr" ? std::max(r.left() + 2, r.centerX() - w / 2) : r.right() - 8 - w;
      if (fClear <= 0 || at > legend(nullptr, x))  // a narrow picture under the names of the sources: the row has its name
        utf8::draw(c, n, at, r.top() + 11, f, fillP(scale(fDrag == Module && fDragMod == k ? 1 : .42f)));
    }
    c->save();
    c->clipRect(in);
    c->translate(in.left(), in.top());
    const SkRect o = SkRect::MakeWH(in.width(), in.height());
    if (k == "spec") spec(c, x, o, fActive);
    else if (k == "sgram") sgram(c, x, o, fActive);
    else if (k == "stereo") stereo(c, x, o, fActive);
    else if (k == "wave") wave(c, x, o, fActive);
    else if (k == "loud") loudness(c, x, o, fActive);
    else corr(c, x, o, fActive);
    c->restore();
    c->restore();
  }
  if (fl) legend(c, x);
  c->restore();
}

// what is measured: always there, faint while the pointer is away
float AnalyserView::legend(SkCanvas* c, const Ctx& x) const {
  const float a = .62f + .38f * eased(), most = bounds().width() - 12;
  const SkFont f = x.text.inter(600, 10.5f);
  float px = 9;
  for (auto& k : fS.src) {
    std::string n = fA.name(k);
    float w = utf8::width(f, n);
    if (w > 130) { while (!n.empty() && utf8::width(f, n + "\u2026") > 130) utf8::pop(n); n += "\u2026"; w = utf8::width(f, n); }
    if (px + 11 > most) return px;
    if (c) c->drawRRect(ui::cornered(SkRect::MakeXYWH(px, 7, 7, 7), 2), fillP(withAlpha(fA.color(k), a)));
    if (c && px + 11 + w <= most) utf8::draw(c, n, px + 11, 14, f, fillP(withAlpha(x.th.ink, a)));
    px += 11 + w + 10;
  }
  return px;
}

void AnalyserView::paintOver(SkCanvas* c, const Ctx&) {
  const SkRect b = bounds();
  if (!floating()) {
    const SkRect e = fS.dock == "bottom" ? SkRect::MakeXYWH(0, 0, b.width(), 1) : fS.dock == "top" ? SkRect::MakeXYWH(0, b.bottom() - 1, b.width(), 1)
                   : fS.dock == "left" ? SkRect::MakeXYWH(b.right() - 1, 0, 1, b.height()) : SkRect::MakeXYWH(0, 0, 1, b.height());
    c->drawRect(e, fillP(white(.12f)));
    return;
  }
  const float e = eased();
  if (e <= 0) return;
  const SkColor line = ui::winEdge(white(.14f));
  SkPaint edge = lineP(withAlpha(line, e * SkColorGetA(line) / 255.f));
  edge.setAntiAlias(true);
  c->drawRRect(winRound(b.makeInset(.5f, .5f)), edge);
  const float in = ui::winCorner(12) * .3f + 2;  // the corner that resizes, clear of the round
  SkPathBuilder g;
  g.moveTo(b.right() - in, b.bottom() - in - 8).lineTo(b.right() - in, b.bottom() - in).lineTo(b.right() - in - 8, b.bottom() - in).close();
  c->drawPath(g.detach(), fillP(white(.35f * e)));
}

void AnalyserView::spec(SkCanvas* c, const Ctx& x, const SkRect& r, bool act) {
  const float w = r.width(), h = r.height(), rng = fS.rng == "auto" ? 72 : std::strtof(fS.rng.c_str(), nullptr);
  const float top = fS.rng == "auto" && fTop > -900 ? fTop : kTop, bot = top - rng;
  auto Y = [&](float db) { return (1 - std::clamp((db - bot) / rng, 0.f, 1.f)) * h; };
  for (float f : {50.f, 100.f, 200.f, 500.f, 1e3f, 2e3f, 5e3f, 1e4f}) {
    const float px = std::round(hzPos(f) * w);
    c->drawRect(SkRect::MakeXYWH(px, 0, 1, h), fillP(scale(.06f)));
    const std::string hz = f >= 1e3f ? std::to_string((int)(f / 1e3f)) + "k" : std::to_string((int)f);
    if ((w > 150 || f == 100 || f == 1e3f || f == 1e4f) && px + 3 + 6 * (float)hz.size() <= w) words(c, x, hz, px + 2, h - 3, scale(.35f));
  }
  for (float db = std::floor(top / 12) * 12; db > bot; db -= 12) c->drawRect(SkRect::MakeXYWH(0, std::round(Y(db)), w, 1), fillP(scale(.05f)));
  if (act)
    for (size_t si = 0; si < fS.src.size(); ++si) {
      const AnaSource& s = fA.source(fS.src[si]);
      const SkColor col = fA.color(fS.src[si]);
      if ((int)s.last.db.size() != kP) continue;
      const int step = w < 200 ? 2 : 1;
      SkPathBuilder lineB, hold;
      bool any = false, vis = false;
      float dash = -100;
      const auto pk = fPeak.find(fS.src[si]);
      for (int i = 0; i < kP; i += step) {
        const float px = i / float(kP - 1) * w, raw = s.last.db[(size_t)i], y = raw > kSilent ? Y(raw + tilt()[(size_t)i]) : h;
        any |= y < h - .5f;
        i ? lineB.lineTo(px, y) : lineB.moveTo(px, y);
        if (fS.hold && pk != fPeak.end()) {
          const float hy = Y(pk->second[(size_t)i]);
          vis |= hy < h - 1;
          if (px >= dash + 5) { dash = px; hold.moveTo(px, hy); }  // two points drawn, three left out
          else if (px <= dash + 2.5f) hold.lineTo(px, hy);
        }
      }
      if (any) {
        SkPaint fill = fillP(col), stroke = lineP(col, 1.5f);
        const bool scheme = !si && fS.col != "track";
        if (scheme) {
          SkColor cs[13];
          SkPoint pts[2] = {{0, 0}, {0, h}};
          int n = 7;
          if (fS.col == "tri" || fS.col == "bass" || fS.col == "rainbow") {
            n = 13;
            pts[1] = {w, 0};
            for (int q = 0; q < n; ++q) cs[q] = posColor(fS.col, q / 12.f, .95f, col);
          } else for (int q = 0; q < n; ++q) cs[q] = lut(fS.col, col)[(size_t)std::lround(255 - q / 6.f * 190)];
          auto sh = SkGradientShader::MakeLinear(pts, cs, nullptr, n, SkTileMode::kClamp);
          fill.setShader(sh);
          stroke.setShader(sh);
        }
        const SkPath path = lineB.detach();
        SkPathBuilder area(path);
        area.lineTo(w, h).lineTo(0, h).close();
        fill.setAlphaf(si ? .1f : scheme ? .3f : .22f);
        c->drawPath(area.detach(), fill);
        stroke.setAntiAlias(true);
        c->drawPath(path, stroke);
      }
      if (vis) {
        SkPaint p = lineP(withAlpha(col, .45f), 1);
        p.setAntiAlias(true);
        c->drawPath(hold.detach(), p);
      }
    }
  for (float db = std::floor(top / 12) * 12; db > bot + 4; db -= 12)
    if (Y(db) >= std::max(10.f, fClear + 8)) words(c, x, (db < 0 ? "\u2212" : "") + std::to_string((int)std::fabs(db)) + " dB", 3, Y(db) - 2, scale(.28f));
}

void AnalyserView::sgram(SkCanvas* c, const Ctx& x, const SkRect& r, bool) {
  const AnaSource& s = fA.source(fS.src[0]);
  const SkColor col = fA.color(fS.src[0]);
  constexpr int R = AnaSource::kRows;
  if (!floating()) c->drawRect(r, fillP(ui::wellGround(0xff07080b)));
  fSg.paint(c, r, s.sgN, AnaSource::kSg, fS.col + std::to_string(col) + fS.src[0], [&](SkCanvas* to, uint64_t first, int n, float x0, float k, float H) {
    SkBitmap bm;  // a pixel per value, stretched to the picture's height
    bm.allocN32Pixels(n, R);
    const bool flat = fS.col != "rainbow" && fS.col != "tri" && fS.col != "bass";
    const Lut* L = flat ? &lut(fS.col, col) : nullptr;
    for (int q = 0; q < n; ++q) {
      const uint8_t* v = &s.sg[size_t((first + (uint64_t)q) % AnaSource::kSg) * R];
      for (int y = 0; y < R; ++y) {
        const uint8_t l = v[R - 1 - y];
        const float f = l / 255.f;
        SkColor p = L ? (*L)[l] : posColor(fS.col, 1 - (y + .5f) / R, f, col);
        *bm.getAddr32(q, y) = l < 5 ? 0 : SkPreMultiplyColor(SkColorSetA(p, (U8CPU)std::min(255.f, 60 + f * 900)));
      }
    }
    bm.setImmutable();
    SkPaint p;
    p.setBlendMode(SkBlendMode::kSrc);
    to->drawImageRect(bm.asImage(), SkRect::MakeLTRB(std::round(x0), 0, std::round(x0 + n * k), H), SkSamplingOptions(SkFilterMode::kNearest), &p);
  });
  for (float f : {100.f, 1e3f, 1e4f}) {
    const float y = std::round(r.height() - hzPos(f) * r.height());
    c->drawRect(SkRect::MakeXYWH(0, y, 5, 1), fillP(scale(.14f)));
    if (y > fClear) words(c, x, f >= 1e3f ? std::to_string((int)(f / 1e3f)) + "k" : "100", 7, y + 3, scale(.4f));
  }
}

void AnalyserView::stereo(SkCanvas* c, const Ctx& x, const SkRect& b, bool act) {
  const float w = b.width(), h = b.height(), cx = w / 2, cy = h / 2, r = std::max(8.f, std::min(w, h) / 2 - 12), k = r * 1.25f;
  SkPaint g = lineP(scale(.16f));
  g.setAntiAlias(true);
  c->drawLine(cx - r, cy - r, cx + r, cy + r, g);
  c->drawLine(cx + r, cy - r, cx - r, cy + r, g);
  c->drawLine(cx, cy - r, cx, cy + r, g);
  c->drawLine(cx - r, cy, cx + r, cy, g);
  words(c, x, "L", cx - r - 1, cy - r + 1, scale(.5f));
  words(c, x, "R", cx + r - 5, cy - r + 1, scale(.5f));
  if (!act) return;
  const AnaSource& s = fA.source(fS.src[0]);
  const SkColor col = fA.color(fS.src[0]);
  SkColor cols[4];
  const float at[4] = {.3f, .5f, .72f, .95f}, fade[4] = {.8f, .5f, .3f, .17f};
  for (int q = 0; q < 4; ++q) cols[q] = levelColor(fS.col, at[q], col, s.b3);
  std::vector<SkPoint> pts[4];
  for (int age = 3; age >= 0; --age) {  // older frames fade out
    const auto& d = s.dots[(size_t)age];
    for (auto& p : pts) p.clear();
    for (size_t i = 0; i + 1 < d.v.size(); i += 2) {
      const float l = d.v[i] * d.scale / 127, rr = d.v[i + 1] * d.scale / 127, sd = (rr - l) * .7071f, m = (l + rr) * .7071f, a = std::max(std::fabs(sd), std::fabs(m));
      if (a >= 1e-4f) pts[std::min(3, (int)(a / .12f))].push_back({cx + std::clamp(sd * k, -r, r), cy - std::clamp(m * k, -r, r)});
    }
    for (int q = 0; q < 4; ++q) {
      if (pts[q].empty()) continue;
      SkPaint p = lineP(withAlpha(cols[q], fade[age]), 1.4f);
      c->drawPoints(SkCanvas::kPoints_PointMode, SkSpan<const SkPoint>(pts[q].data(), pts[q].size()), p);
    }
  }
  if (std::min(w, h) < 170) return;
  double ll = 0, rr = 0;
  const auto& d = s.dots[0];
  for (size_t i = 0; i + 1 < d.v.size(); i += 2) { ll += d.v[i] * d.v[i]; rr += d.v[i + 1] * d.v[i + 1]; }
  words(c, x, "Corr " + fmt("%+.2f", s.corr), 4, h - 16, white(.55f));
  words(c, x, "Bal " + (ll + rr > 0 ? fmt("%.1f dB", 10 * std::log10((rr + 1e-9) / (ll + 1e-9))) : std::string("\u2013")), 4, h - 5, white(.55f));
}

void AnalyserView::wave(SkCanvas* c, const Ctx& x, const SkRect& r, bool) {
  const AnaSource& s = fA.source(fS.src[0]);
  const SkColor col = fA.color(fS.src[0]);
  const float mid = r.height() / 2;
  c->drawRect(SkRect::MakeXYWH(0, std::round(mid), r.width(), 1), fillP(scale(.07f)));
  fWave.paint(c, r, s.waveN, AnaSource::kWave, fS.col + std::to_string(col) + fS.src[0], [&](SkCanvas* to, uint64_t first, int n, float x0, float k, float H) {
    for (int q = 0; q < n; ++q) {
      const AnaSource::Col& v = s.wave[size_t((first + (uint64_t)q) % AnaSource::kWave)];
      const float a0 = std::round(x0 + q * k), a1 = std::round(x0 + (q + 1) * k), m = H / 2;
      SkPaint p;
      if (v.beat) { p.setColor(v.beat == 2 ? SkColorSetARGB(102, 245, 200, 76) : white(.1f)); to->drawRect(SkRect::MakeLTRB(a0, 0, a1, H), p); }
      const float up = std::clamp(v.mx, 0.f, 1.f) * m * .94f, dn = std::clamp(-v.mn, 0.f, 1.f) * m * .94f;
      if (up + dn < .4f) continue;
      const float amp = std::max(v.mx, -v.mn);
      p.setColor(amp >= .999f ? 0xffff2d55 : levelColor(fS.col, std::pow(std::min(1.f, amp), .7f), col, v.b3));
      to->drawRect(SkRect::MakeLTRB(a0, m - up, a1, m + dn + k), p);
    }
  });
  if (r.height() <= 40) return;
  const int seen = (int)std::min<uint64_t>(s.waveN, (uint64_t)std::min((int)r.width(), AnaSource::kWave));
  for (int q = 1; q <= seen; ++q) {
    const AnaSource::Col& v = s.wave[size_t((s.waveN - (uint64_t)q) % AnaSource::kWave)];
    if (v.beat == 2) words(c, x, std::to_string(v.bar), r.right() - q + 3, 10 + fClear, withAlpha(0xfff5c84c, .8f * (floating() ? eased() : 1)));
  }
}

void AnalyserView::loudness(SkCanvas* c, const Ctx& x, const SkRect& r, bool act) {
  const LoudModel& L = fA.loud;
  const LoudTarget& T = L.target();
  const float w = r.width(), h = r.height(), lo = -42, hi = 0, top = 8, bot = h - 14;
  auto Y = [&](float v) { return top + (1 - std::clamp((v - lo) / (hi - lo), 0.f, 1.f)) * (bot - top); };
  const bool txt = w >= 118;
  const float bw = std::clamp(((txt ? w * .42f : w) - 24) / 3 - 3, 5.f, 13.f), bx = 22, bars = 3 * (bw + 3);
  for (int d : {0, -12, -24, -36}) {
    words(c, x, (d ? "\u2212" : "") + std::to_string(std::abs(d)), 2, Y((float)d) + 3, scale(.3f));
    c->drawRect(SkRect::MakeXYWH(bx - 3, std::round(Y((float)d)), bars + 3, 1), fillP(scale(.07f)));
  }
  c->drawRect(SkRect::MakeLTRB(bx - 3, Y(T.lufs + 1), bx + bars, Y(T.lufs - 1)), fillP(SkColorSetARGB(41, 62, 207, 142)));
  const std::pair<const char*, float> v[3] = {{"M", L.M}, {"S", L.S}, {"I", L.I}};
  const SkColor col = fA.color("@master");
  for (int i = 0; i < 3; ++i) {
    const float px = bx + i * (bw + 3), l = v[i].second;
    c->drawRect(SkRect::MakeLTRB(px, top, px + bw, bot), fillP(white(.06f)));
    if (l > -69 && (act || i == 2)) {
      const SkColor cc = fS.col == "track" ? col : lut(fS.col, col)[(size_t)std::lround(70 + std::clamp((l - lo) / (hi - lo), 0.f, 1.f) * 185)];
      c->drawRect(SkRect::MakeLTRB(px, Y(l), px + bw, bot), fillP(i && l > T.lufs + 1.5f ? 0xfff5c84c : cc));
    }
    words(c, x, v[i].first, px + bw / 2 - 3, h - 3, white(.45f));
  }
  c->drawRect(SkRect::MakeXYWH(bx - 3, Y(T.lufs), bars + 3, 1.5f), fillP(0xff3ecf8e));
  if (!txt) return;
  const float tx = bx + bars + 8, tp = L.tpMax > 1e-6f ? 20 * std::log10(L.tpMax) : -90;
  auto num = [](float n) { return (n < -.05f ? "\u2212" : "") + fmt("%.1f", std::fabs(n)); };
  const SkColor plain = 0xffeef1f6, hot = 0xfff5c84c;
  struct Row { const char* l; std::string v; const char* u; SkColor c; };
  const Row rows[4] = {{"Short-term", loudNumber(L.S), "LUFS", L.S > -69 && L.S > T.lufs + 2 ? hot : plain},
                       {"Integrated", loudNumber(L.I), "LUFS", L.I <= -69 ? plain : std::fabs(L.I - T.lufs) <= 1 ? 0xff6fe6ae : L.I > T.lufs + 1 ? hot : plain},
                       {"True peak", tp > -89 ? num(tp) : "\u2013", "dBTP", tp > T.dbtp ? 0xffff8a8a : plain},
                       {"Range", L.I > -69 ? num(L.lra) : "\u2013", "LU", plain}};
  const int n = h >= 112 ? 4 : h >= 84 ? 3 : 2;
  const float rh = std::min(27.f, (h - 6) / n);
  for (int i = 0; i < n; ++i) {
    const float y = 4 + i * rh;
    if (rh >= 22) {
      words(c, x, rows[i].l, tx, y + 8, white(.42f));
      words(c, x, rows[i].v, tx, y + 21, rows[i].c, 12);
      words(c, x, rows[i].u, tx + textW(x, rows[i].v, 12, true) + 5, y + 21, white(.35f));
    } else {
      words(c, x, rows[i].l, tx, y + rh / 2 + 3, white(.42f));
      words(c, x, rows[i].v, tx + 60, y + rh / 2 + 3, rows[i].c, 11);
    }
  }
  const float gx = tx + 118;  // wide and tall: the last 30 seconds
  if (w - gx >= 70 && h >= 100) drawLoudHistory(c, x, L, SkRect::MakeLTRB(gx, 6, w - 4, h - 14), 30, T.lufs - 24, T.lufs + 9, true);
}

void AnalyserView::corr(SkCanvas* c, const Ctx& x, const SkRect& r, bool act) {
  const AnaSource& s = fA.source(fS.src[0]);
  const float w = r.width(), h = r.height(), v = s.corr;
  const bool on = act && s.hasCorr, flat = w >= h;
  const SkColor sc = fA.color(fS.src[0]), col = v < 0 ? 0xffff5f6b : fS.col == "track" ? sc : lut(fS.col, sc)[(size_t)std::lround(110 + std::clamp(v, 0.f, 1.f) * 145)];
  const float len0 = flat ? 14 : 18, len1 = flat ? w - 14 : h - 22, th = std::clamp((flat ? h : w) - 22, 4.f, 10.f), mid = std::round((flat ? h : w) / 2) - (flat ? 3 : 0);
  auto at = [&](float q) { const float u = (std::clamp(q, -1.f, 1.f) + 1) / 2; return flat ? len0 + u * (len1 - len0) : len1 - u * (len1 - len0); };
  auto bar = [&](float a, float b, float t, SkColor cc) {
    if (a > b) std::swap(a, b);
    c->drawRect(flat ? SkRect::MakeLTRB(a, mid - t / 2, b, mid + t / 2) : SkRect::MakeLTRB(mid - t / 2, a, mid + t / 2, b), fillP(cc));
  };
  bar(at(-1), at(0), th, SkColorSetARGB(41, 255, 95, 107));
  bar(at(0), at(1), th, white(.07f));
  if (on) {
    bar(at(0), at(v), th, col);
    bar(at(v) - 1, at(v) + 1, th + 4, SK_ColorWHITE);
    bar(at(s.corrLo), at(s.corrLo) + 1, th, white(.5f));
  }
  const std::string num = fmt("%+.2f", v);
  if (flat) {
    words(c, x, "-1", len0 - 8, h - 3, scale(.4f));
    words(c, x, "0", at(0) - 3, h - 3, scale(.4f));
    words(c, x, "+1", len1 - 8, h - 3, scale(.4f));
    if (on && w > 150) words(c, x, num, at(.5f) - 12, h - 3, col);
  } else {
    const float tx = mid + th / 2 + 4;
    words(c, x, "+1", tx, len0 + 6, scale(.4f));
    words(c, x, "0", tx, at(0) + 3, scale(.4f));
    words(c, x, "-1", tx, len1, scale(.4f));
    if (on) words(c, x, num, std::max(1.f, mid - 14), h - 5, col);
  }
}

// ============================================================================================ the small one in the transport bar

AnaMini::AnaMini(Analysers& a, std::function<void()> f) : Button("", std::move(f)), fA(a) {
  width(kW);
  height(kH);
  outset = 0;
  menuMark = false;
  glows = false;
  fLabel->setHidden(true);
}

bool AnaMini::seen() const {
  if (!window()) return false;
  for (const View* v = this; v; v = v->parent()) if (v->hidden() || v->alpha <= 0.004f) return false;
  return true;
}

void AnaMini::paint(SkCanvas* c, const Ctx& x) {
  if (mixHidden()) return;
  ++frames;
  const SkRect b = bounds(), r = b.makeInset(4, 5);
  const bool on = fA.isOpen(), hot = hovered();
  if (on || hot) c->drawRRect(ui::cornered(b.makeInset(0, 1), 6), fillP(withAlpha(on ? x.th.accent : x.th.ink, on ? .16f : .08f)));
  const SkColor ink = on ? x.th.accent : x.th.flat ? (hot ? x.th.ink : x.th.lab) : pageC(hot ? 0xffffffff : 0xffb4b8c4);  // colour: the bar's own greys in the old look
  c->drawRect(SkRect::MakeLTRB(r.left(), r.bottom(), r.right(), r.bottom() + 1), fillP(withAlpha(ink, .35f)));
  if (!fA.sounding("@master", now())) return;
  const std::vector<float>& db = fA.source("@master").last.db;
  if ((int)db.size() != kP) return;
  constexpr int kPts = 25;
  SkPathBuilder l;
  for (int i = 0; i < kPts; ++i) {  // the loudest of the pitches each point stands for
    float top = -300;
    for (int q = i * kP / kPts; q < (i + 1) * kP / kPts; ++q) if (db[(size_t)q] > kSilent) top = std::max(top, db[(size_t)q] + tilt()[(size_t)q]);
    const SkPoint p{r.left() + r.width() * i / float(kPts - 1), r.bottom() - r.height() * std::clamp((top - (kTop - 60)) / 60, 0.f, 1.f)};
    i ? l.lineTo(p) : l.moveTo(p);
  }
  const SkPath line = l.detach();
  SkPathBuilder area(line);
  area.lineTo(r.right(), r.bottom()).lineTo(r.left(), r.bottom()).close();
  c->drawPath(area.detach(), fillP(withAlpha(ink, .2f)));
  SkPaint p = lineP(ink, 1.2f);
  p.setAntiAlias(true);
  c->drawPath(line, p);
}

}  // namespace fn::ui
