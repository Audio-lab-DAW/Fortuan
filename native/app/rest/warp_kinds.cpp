// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see warp_kinds.h.
#include "rest/warp_kinds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/warp_bar.h"
#include "clipfx/panel.h"
#include "clipfx/pitch.h"
#include "core/app_core.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/utils/SkParsePath.h"
#include "rest/analysis.h"
#include "rest/clip_modes.h"
#include "rest/rest_util.h"

namespace fn::rest {
using namespace fn::ui;

const std::vector<WarpKind>& warpKinds() {
  static const std::vector<WarpKind> k = {
      {"auto", "Auto", "M8 2L9.4 6.6L14 8L9.4 9.4L8 14L6.6 9.4L2 8L6.6 6.6Z", "Listens to each piece: Drums for drums, Full Mix for everything else"},
      {"beats", "Drums", "M3 13V3M3 3L6 13M8 13V6M8 6L10 13M12 13V4M12 4L14 13", "Every hit stays sharp: drums, loops, percussion"},
      {"cx", "Full Mix", "M2 5C4 3 6 7 8 5S12 3 14 5M2 8.5C4 6.5 6 10.5 8 8.5S12 6.5 14 8.5M2 12C4 10 6 14 8 12S12 10 14 12", "Whole songs, chords and voices together"},
      {"ton", "Solo", "M2 8C3.5 2 5.5 2 7 8S10.5 14 12 8L14 5", "One voice or one instrument, note by note"},
      {"tex", "Texture", "M3 4h.01M7 3h.01M11 5h.01M13 9h.01M5 8h.01M9 9h.01M3 12h.01M7 13h.01M11 12.5h.01", "Noise, crowds, pads and landscapes"},
      {"pitch", "Tape", "M2.5 8a2.6 2.6 0 1 0 5.2 0a2.6 2.6 0 1 0 -5.2 0M8.3 8a2.6 2.6 0 1 0 5.2 0a2.6 2.6 0 1 0 -5.2 0M5 10.6H11", "Slower is lower, faster is higher, like tape"},
      {"", "Smooth", "M2 10C5 3 11 3 14 10", "How older clips were stretched"}};
  return k;
}

namespace {
std::string plain(const std::string& k) { return k == "smooth" ? std::string() : k; }

double secAt(const std::vector<std::pair<double, double>>& P, double s) {  // second of the recording -> the other side of its markers
  size_t i = 1;
  while (i + 1 < P.size() && P[i].first < s) ++i;
  return P[i - 1].second + (P[i].second - P[i - 1].second) * (s - P[i - 1].first) / std::max(1e-9, P[i].first - P[i - 1].first);
}
}  // namespace

std::vector<float> kindPicture(const clipfx::ClipJob& j, const clipfx::Buf& rec, const std::string& kind, double s0, double s1, int n, std::string* autoTook) {
  std::vector<float> out((size_t)n, 0.f);
  clipfx::ClipJob k = j;
  auto& P = j.warp.pts;
  if (P.size() < 2 || s1 - s0 < .05) return out;
  const size_t a = (size_t)(s0 * rec.sr);
  const clipfx::Buf cut = rec.slice(a, (size_t)((s1 - s0) * rec.sr));
  if (!cut.frames()) return out;
  const double b0 = secAt(P, s0);
  k.warp.on = true;
  k.warp.mode = kind;
  k.warp.kinds.clear();
  k.warp.pts = {{0, 0}};
  for (const auto& [s, b] : P) if (s > s0 + .01 && s < s1 - .01) k.warp.pts.push_back({s - s0, b - b0});
  k.warp.pts.push_back({s1 - s0, secAt(P, s1) - b0});
  k.warp.how = song::shifted(j.warp.how, s0);
  k.tempo = {};
  const clipfx::Buf w = clipfx::warpRender(cut, k);
  if (autoTook) *autoTook = clipfx::autoTakes(cut);
  const size_t N = w.frames();
  float top = 1e-4f;
  for (int i = 0; i < n && N; ++i) {
    for (size_t x = N * (size_t)i / (size_t)n; x < N * (size_t)(i + 1) / (size_t)n; ++x) for (const auto& c : w.ch) out[(size_t)i] = std::max(out[(size_t)i], std::fabs(c[x]));
    top = std::max(top, out[(size_t)i]);
  }
  for (float& v : out) v /= top;
  return out;
}

namespace {
constexpr float kTileW = 138, kTileH = 74, kGap = 8;
constexpr int kDots = 126;
View* gCard = nullptr;

class Tile : public View {
 public:
  Tile(const WarpKind& k, std::function<void()> f) : kind(k), fRun(std::move(f)) {
    width(kTileW).height(kTileH);
    tip = k.tip;
    fIcon = SkParsePath::FromSVGString(k.icon).value_or(SkPath());
  }
  const WarpKind& kind;
  std::vector<float> wave;
  std::string took;      // Auto: what it takes here
  SkColor color = 0;
  bool on = false;
  std::string describe() const override { return kind.name; }
  bool canFocus() const override { return true; }
  bool enterPresses() const override { return true; }
  bool hitSelf(SkPoint) const override { return true; }
  void hoverChanged() override { invalidate(); }
  bool pointer(const PointerEvent& e, SkPoint) override {
    if (e.kind == PointerEvent::Down && e.button == 0) { fRun(); return true; }
    return e.kind == PointerEvent::Up;
  }
  bool key(const KeyEvent& e) override {
    if (!e.down || (e.key != Key::Enter && e.key != Key::Space)) return false;
    fRun();
    return true;
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    const SkRect r = bounds();
    const float cr = ctlCorner(7);
    SkPaint bg = fillP(on ? mix(color, x.th.well, .22f) : hovered() ? mix(x.th.ink, x.th.well, .08f) : x.th.well);
    bg.setAntiAlias(true);
    c->drawRoundRect(r, cr, cr, bg);
    const SkColor ink = on ? x.th.ink : x.th.mut;
    c->save();
    c->translate(r.left() + 7, r.top() + 5);
    c->scale(.95f, .95f);
    SkPaint p = lineP(on ? color : ink, 1.5f);
    p.setAntiAlias(true);
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeJoin(SkPaint::kRound_Join);
    c->drawPath(fIcon, p);
    c->restore();
    textAt(c, x, kind.name, r.left() + 27, r.top() + 17, 12, ink, false, true);
    if (!took.empty()) textAt(c, x, took, r.right() - 7 - textW(x, took, 10), r.top() + 17, 10, x.th.mut);
    const SkRect w = SkRect::MakeLTRB(r.left() + 6, r.top() + 26, r.right() - 6, r.bottom() - 6);
    if (wave.size() > 1) {  // one filled shape
      SkPathBuilder b;
      const float mid = w.centerY(), h = w.height() / 2, st = w.width() / (float)(wave.size() - 1);
      b.moveTo(w.left(), mid - wave[0] * h);
      for (size_t i = 1; i < wave.size(); ++i) b.lineTo(w.left() + st * (float)i, mid - std::max(.012f, wave[i]) * h);
      for (size_t i = wave.size(); i-- > 0;) b.lineTo(w.left() + st * (float)i, mid + std::max(.012f, wave[i]) * h);
      b.close();
      SkPaint f = fillP(withAlpha(color, on ? 1.f : .62f));
      f.setAntiAlias(true);
      c->drawPath(b.detach(), f);
    } else c->drawRect(SkRect::MakeXYWH(w.left(), w.centerY(), w.width(), 1), fillP(x.th.line));
    if (on) {
      SkPaint e = lineP(color, 1.6f);
      e.setAntiAlias(true);
      c->drawRoundRect(r.makeInset(.8f, .8f), cr, cr, e);
    }
  }

 private:
  std::function<void()> fRun;
  SkPath fIcon;
};

class KindsCard : public Box {
 public:
  KindsCard(AppCore& app, std::string id, std::vector<double> pieces) : Box(Box::Panel, 8, true), fApp(app), fId(std::move(id)), fPieces(std::move(pieces)), fPart(!fPieces.empty()) {
    padding(12).gap(10);
    const song::Clip* c = clip();
    const bool smooth = c && c->warpOn && (song::plainKind(c->warpMode) || uses(*c, "smooth"));
    View* r = add<View>();
    r->row().gap(6).alignItems(1);
    fWarp = r->add<Toggle>(c && c->warpOn, [this](bool on) { if (S() && S()->setWarp(fId, on, nullptr, false)) A()->edited(); build(); });
    fWarp->tip = "Warp: clip follows song's tempo";
    r->add<Label>("Warp", 1);
    if (fPart) {
      r->add<View>()->width(10);
      fScope[0] = r->add<Button>(fPieces.size() > 1 ? "These Pieces" : "This Piece", [this] { fPart = true; build(); });
      fScope[1] = r->add<Button>("Whole Clip", [this] { fPart = false; build(); });
    }
    if (A()->tool != ArrangeScreen::Tool::Warp) {
      r->add<View>()->grow(1);
      r->add<Button>("Large warp view", [this] {
        const std::string id = fId;
        if (window()) window()->closeLayer(this);
        if (ModeBar* M = clipModes()) M->open(ModeBar::Warp, id);
      })->tip = "Move its markers, hits and pitch line";
    }
    View* row = nullptr;
    size_t n = 0;
    for (const WarpKind& k : warpKinds()) {
      if (!*k.key && !smooth) continue;
      if (n++ % 3 == 0) { row = add<View>(); row->row().gap(kGap); }
      Tile* t = row->add<Tile>(k, [this, key = std::string(k.key)] { pick(key); });
      fTiles.push_back(t);
    }
    fSet = add<View>();
    fSet->gap(6);
    build();
    draw();
  }
  ~KindsCard() override { if (gCard == this) gCard = nullptr; }
  std::string describe() const override { return "Stretch"; }
  bool key(const KeyEvent& e) override {
    if (!e.down || e.key != Key::Escape) return false;
    if (window()) window()->closeLayer(this);
    return true;
  }

 private:
  AppCore& fApp;
  std::string fId;
  std::vector<double> fPieces;
  bool fPart;
  std::vector<Tile*> fTiles;
  std::array<Button*, 2> fScope{};
  Toggle* fWarp = nullptr;
  View* fSet = nullptr;
  std::string fShown = "?";
  int fJob = 0;
  std::shared_ptr<int> fLive = std::make_shared<int>(0);  // a worker's answer for a closed card is dropped

  ArrangeScreen* A() const { return fApp.arrangement(); }
  song::Song* S() const { return songOf(fApp); }
  const song::Clip* clip() const {
    int t, c;
    return S() && S()->findClip(fId, t, c) ? &S()->tracks[(size_t)t].clips[(size_t)c] : nullptr;
  }
  static bool uses(const song::Clip& c, const std::string& kind) {
    for (const auto& k : song::pieceKinds(c.warp)) if (k == kind) return true;
    return false;
  }
  std::string now() const {
    const song::Clip* c = clip();
    if (!c || !c->warpOn) return "off";
    return plain(fPart ? S()->warpKindAt(*c, fPieces[0]) : c->warpMode);
  }

  void pick(const std::string& key) {
    song::Song* s = S();
    if (!s || !clip()) return;
    const size_t n = s->history().undoSteps().size();
    if (!clip()->warpOn) s->setWarp(fId, true, nullptr, false);
    s->setWarpKind(fId, fPart ? fPieces : std::vector<double>(), key.empty() && fPart ? "smooth" : key);
    if (s->history().undoSteps().size() > n + 1) s->squashSince(n, "Stretch kind");
    A()->edited();
    build();
  }

  // the settings of the kind that is on
  void build() {
    const song::Clip* c = clip();
    if (!c) return;
    const std::string k = now();
    if (fWarp) fWarp->setOn(c->warpOn);
    for (Tile* t : fTiles) {
      t->on = k == t->kind.key;
      const SkColor col = [&] { int a, b; return S()->findClip(fId, a, b) ? S()->tracks[(size_t)a].color : SkColor(0xff4cc9f0); }();  // colour: only when its track is gone
      t->color = col;
      t->invalidate();
    }
    if (fScope[0]) { fScope[0]->setOn(fPart); fScope[1]->setOn(!fPart); }
    if (k == fShown) return;
    fShown = k;
    fSet->clearChildren();
    if (k == "beats" || k == "auto") {
      choice("Gaps", {{"", "Repeat", "End of each hit goes on"}, {"b", "Back and Forth", "It goes on backwards, then forwards"}, {"o", "Silence", "Nothing between hits"}},
             [this] { return clip() ? clip()->warpHow.gap : std::string(); }, [](song::WarpHow& h, const std::string& v) { h.gap = v; }, "Gaps");
      slide("Ring", "How long each hit rings before it dies away", 0, 100, 100, [](const song::WarpHow& h) { return h.env; }, [](song::WarpHow& h, double v) { h.env = v; }, "%.0f%%");
    }
    if (k == "cx" || k == "auto") quality();
    if (k == "ton") slide("Grain", "Short follows fast playing, long keeps low notes clean", .25, 4, 1, [](const song::WarpHow& h) { return h.tones; }, [](song::WarpHow& h, double v) { h.tones = v; }, "\xC3\x97%.2f", true);
    if (k == "tex") {
      slide("Grain", "Size of the pieces the sound is made of", 10, 400, 60, [](const song::WarpHow& h) { return h.grain; }, [](song::WarpHow& h, double v) { h.grain = v; }, "%.0f ms", true);
      slide("Scatter", "How far grains are thrown about", 0, 1, .25, [](const song::WarpHow& h) { return h.flux; }, [](song::WarpHow& h, double v) { h.flux = v; }, "%.0f%%", false, 100);
    }
    if (k != "off") slide("Tighten", "The sound between two hits dies away: drier, tighter", 0, 1, 0, [](const song::WarpHow& h) { return h.tight; }, [](song::WarpHow& h, double v) { h.tight = v; }, "%.0f%%", false, 100);
    relayout();
  }

  using Get = std::function<double(const song::WarpHow&)>;
  using Set = std::function<void(song::WarpHow&, double)>;
  void slide(const char* name, const char* tip, double lo, double hi, double def, Get get, Set set, const char* f, bool log = false, double show = 1) {
    auto to = [=](float x) { return log ? lo * std::pow(hi / lo, (double)x) : lo + (hi - lo) * (double)x; };
    auto from = [=](double v) { return (float)(log ? std::log(v / lo) / std::log(hi / lo) : (v - lo) / (hi - lo)); };
    Slider* s = fSet->add<Slider>(kTileW * 3 + kGap * 2);
    s->nameWidth = 58;
    s->setLook(Slider::Named, name);
    s->tip = tip;
    s->format = [=](float x) { char t[32]; std::snprintf(t, sizeof t, f, to(x) * show); return std::string(t); };
    s->defaultValue = from(def);
    s->setValue(from(clip() ? get(clip()->warpHow) : def));
    s->onChange = [this, to, set, name = std::string(name), s](float x) {
      if (!clip()) return;
      song::WarpHow h = clip()->warpHow;
      set(h, to(x));
      if (S()->setWarpHow(fId, h, name.c_str(), true)) A()->liveEdited();
      if (!s->dragging()) settle();
    };
    s->onDone = [this] { settle(); };
  }
  void settle() { S()->endGesture(); A()->edited(); draw(); }

  struct Opt { const char *key, *name, *tip; };
  void choice(const char* name, std::vector<Opt> o, std::function<std::string()> get, std::function<void(song::WarpHow&, const std::string&)> set, const char* label) {
    View* r = row(name);
    auto all = std::make_shared<std::vector<std::pair<std::string, Button*>>>();
    for (const Opt& k : o) {
      Button* b = r->add<Button>(k.name, [this, all, set, get, label, key = std::string(k.key)] {
        song::WarpHow h = clip()->warpHow;
        set(h, key);
        if (S()->setWarpHow(fId, h, label, false)) { A()->edited(); draw(); }
        for (auto& [q, w] : *all) w->setOn(q == get());
      });
      b->tip = k.tip;
      b->setOn(get() == k.key);
      all->push_back({k.key, b});
    }
  }
  void quality() {
    View* r = row("Quality");
    auto all = std::make_shared<std::vector<std::pair<std::string, Button*>>>();
    for (const Opt& k : {Opt{"l", "Light", "Quick to make"}, {"", "Normal", ""}, {"h", "High", "Finest, takes longer to make"}}) {
      Button* b = r->add<Button>(k.name, [this, all, key = std::string(k.key)] {
        S()->editClip(fId, "Stretch quality", [&](fm::Value& v) {
          fm::Value w = v.get("warp");
          v = fm::objWith(v, fm::key("warp"), key.empty() ? (w.find("q") ? fm::objWithout(w, fm::key("q")) : w) : fm::objWith(w, fm::key("q"), fm::Value::str(key)));
          return true;
        }, false);
        A()->edited();
        for (auto& [q, w] : *all) w->setOn(clip() && clip()->warpQ == q);
        draw();
      });
      b->tip = k.tip;
      b->setOn(clip() && clip()->warpQ == k.key);
      all->push_back({k.key, b});
    }
  }
  View* row(const char* name) {
    View* r = fSet->add<View>();
    r->row().alignItems(1).gap(4);
    r->add<Label>(name, 1, Label::Lab)->width(58);
    return r;
  }

  // the pictures: two seconds of the clip where it is loudest near its start, or the piece
  void draw() {
    song::Song* s = S();
    const song::Clip* c = clip();
    auto fx = clipfx::lastInstalled().lock();
    const auto rec = c && fx ? fx->model().source(c->buf) : nullptr;
    if (!rec || !rec->frames()) return;
    clipfx::ClipJob j = clipfx::parseClip(s->clipValue(fId), s->bpm, &s->tempo, &s->sigs);
    if (!j.warp.on || j.warp.pts.size() < 2) {
      j.warp.pts.clear();
      for (const auto& q : s->plainWarp(*c)) j.warp.pts.push_back({q.s, q.b});
      if (j.warp.pts.size() < 2) return;
    }
    double s0 = std::max(0.0, s->secondOfBeat(*c, c->start)), s1 = rec->seconds();
    if (fPart) for (size_t i = 0; i + 1 < c->warp.size(); ++i) if (fPieces[0] >= c->warp[i].s && fPieces[0] < c->warp[i + 1].s) { s0 = c->warp[i].s; s1 = c->warp[i + 1].s; }
    s1 = std::min({s1, s0 + 2, rec->seconds()});
    if (s1 - s0 < .1) s0 = std::max(0.0, s1 - .5);
    std::vector<std::string> kinds;
    for (Tile* t : fTiles) kinds.push_back(t->kind.key);
    const int n = ++fJob;
    background(fApp, [this, live = std::weak_ptr<int>(fLive), n, j, rec, kinds, s0, s1]() -> std::function<void()> {
      std::vector<std::vector<float>> W;
      std::string took;
      for (const std::string& k : kinds) {
        if (live.expired()) return [] {};
        W.push_back(kindPicture(j, *rec, k, s0, s1, kDots, k == "auto" ? &took : nullptr));
      }
      return [this, live, n, W, took] {
        if (live.expired() || n != fJob) return;
        for (size_t i = 0; i < fTiles.size() && i < W.size(); ++i) {
          fTiles[i]->wave = W[i];
          if (std::string(fTiles[i]->kind.key) == "auto") fTiles[i]->took = took.empty() ? "" : song::kindName(took);
          fTiles[i]->invalidate();
        }
      };
    });
  }
};
}  // namespace

void openWarpKinds(AppCore& app, const std::string& id, std::vector<double> pieces, SkPoint at) {
  song::Song* S = songOf(app);
  int t, c;
  if (!S || !S->findClip(id, t, c) || S->tracks[(size_t)t].clips[(size_t)c].midi) return;
  if (gCard && app.ui().hasLayer(gCard)) app.ui().closeLayer(gCard);
  gCard = app.ui().openLayer(std::make_unique<KindsCard>(app, id, std::move(pieces)), at, false, true);
}

void installWarpKinds(AppCore& app) {
  AppCore* ap = &app;
  app.arrangement()->onKinds = [ap](const std::string& id, const std::vector<double>& pieces, SkPoint at) { openWarpKinds(*ap, id, pieces, at); };
}
}  // namespace fn::rest
