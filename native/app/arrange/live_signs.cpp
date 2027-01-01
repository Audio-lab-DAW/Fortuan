// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See live_signs.h. Cost (docs/perf/cpu-rules.md): nothing while the song stands. While it plays the line moves with the meters,
// 30 times a second at most, as an overlay of four thin strips; the plate is painted again only while a part waits, and of the
// beat lamps two are painted again, once a beat.
#include "arrange/live_signs.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/live_row.h"
#include "arrange/sections.h"
#include "arrange/live_stage.h"
#include "arrange/song_grid.h"
#include "core/ui/flat.h"
#include "core/ui/theme.h"
#include "core/ui/win_tab.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkTrimPathEffect.h"
#include "mixer/mixer.h"
#include "pianoroll/piano_roll.h"
#include "yoga/Yoga.h"

namespace fn::ui {
namespace {

constexpr double kDropT = 0.45, kEdgeT = 0.65, kWordT = 1.1;
constexpr float kStrip = 12, kThin = 3, kThick = 7, kBar = 6, kBarThick = 10, kPlateW = 52, kPlateH = 18, kLampW = 18, kLampGap = 5, kLampOff = 14;

void place(View* v, float l, float t, float r, float b, float w, float h) {  // below 0: that side is free
  YGNodeStyleSetPositionType(v->node(), YGPositionTypeAbsolute);
  if (l >= 0) YGNodeStyleSetPosition(v->node(), YGEdgeLeft, l);
  if (t >= 0) YGNodeStyleSetPosition(v->node(), YGEdgeTop, t);
  if (r >= 0) YGNodeStyleSetPosition(v->node(), YGEdgeRight, r);
  if (b >= 0) YGNodeStyleSetPosition(v->node(), YGEdgeBottom, b);
  if (w >= 0) v->width(w);
  if (h >= 0) v->height(h);
}

class Side : public View {
 public:
  explicit Side(LiveSigns* s) : fS(s) { outset = 0; }
  bool hitSelf(SkPoint) const override { return false; }
  void covers(std::vector<SkRRect>&) const override {}
  void paintOverlay(SkCanvas* c, const Ctx& x) override {
    const SkRect f = frame();
    c->clipRect(bounds());
    c->translate(-f.left(), -f.top());
    fS->drawEdge(c, x);
  }

 private:
  LiveSigns* fS;
};

class Word : public View {
 public:
  explicit Word(LiveSigns* s) : fS(s) { outset = 0; }
  bool hitSelf(SkPoint) const override { return false; }
  void covers(std::vector<SkRRect>&) const override {}
  void paintOverlay(SkCanvas* c, const Ctx& x) override { fS->drawWord(c, x, bounds()); }

 private:
  LiveSigns* fS;
};

}  // namespace

// ============================================================================================ the plate in the top row

LivePlate::LivePlate(ArrangeScreen* s) : fS(s) {
  place(this, 0, 0, 0, 0, -1, -1);
  outset = 0;
  clips = true;
  scrolls = 2;  // it drops in from above
  cursor = Cursor::Point;
  tip = "Live is on. Click: its menu";
  setHidden(true);
}

// in the middle of the window, or as near to it as the row has room
SkRect LivePlate::plate() const {
  const float w = bounds().width(), k = std::max(0.01f, winScale());
  const float mid = window() ? (window()->size().width() / 2 - winRect().left()) / k : w / 2;
  const float x = std::round(std::clamp(mid - kPlateW / 2, 0.f, std::max(0.f, w - kPlateW)));
  return SkRect::MakeXYWH(x, 5, std::min(kPlateW, w), kPlateH);
}

SkRect LivePlate::lamp(int i) const {
  const SkRect q = plate();
  return SkRect::MakeXYWH(q.right() + kLampOff + (float)i * (kLampW + kLampGap), q.top(), kLampW, kPlateH);
}

int LivePlate::lamps() const {
  return fS->liveLook().beat && lamp(fBeats - 1).right() <= bounds().width() ? fBeats : 0;
}

void LivePlate::show(bool on) {
  if (on != hidden()) return;
  fLight = 1;
  fBeat = -1;
  setHidden(!on);
  fDrop.end();
  if (on) {
    fDrop.w.jump(0);
    fDrop.to = 0;
    fDrop.aim(1, kDropT);
    animate();
  }
  if (parent()) parent()->invalidate();
}

bool LivePlate::tick(double now) {
  const bool on = fDrop.step(now);
  invalidate();
  return on;
}

void LivePlate::beatTo(double beat, bool playing) {
  if (hidden()) return;
  // the lamps: which beat of the bar it is
  int beats = 4, at = -1;
  if (const song::Song* S = fS->song()) {
    const song::SigMap::Pos p = S->sigs.pos(std::max(0.0, beat) + 1e-6);
    beats = p.sig ? std::clamp(p.sig->n, 1, 16) : 4;
    if (playing) at = std::clamp((int)(p.in / p.len * beats), 0, beats - 1);
  }
  if (beats != fBeats) {
    fBeats = beats;
    fBeat = at;
    invalidate();
  } else if (at != fBeat) {
    const int was = std::exchange(fBeat, at);
    if (lamps()) for (int i : {was, at}) if (i >= 0) invalidate(lamp(i).makeOutset(1, 1));
  }
  const song::LivePlay& L = fS->livePlay();
  const bool waits = playing && (!L.waiting().empty() || L.songWaits());
  float to = 1;
  if (waits) {
    const double in = beat - std::floor(beat);
    to = Tween::instant ? 1.f : 0.25f + 0.75f * (float)std::exp(-in * 3.2);
  }
  if (std::fabs(to - fLight) < 0.02f && playing == fPlays) return;
  fLight = to;
  fPlays = playing;
  invalidate(plate().makeOutset(1, 1));
}

void LivePlate::paint(SkCanvas* c, const Ctx& x) {
  const Theme& th = x.th;
  const float in = fDrop.at(x.now);
  SkRect q = plate();
  q.offset(0, -(1 - in) * 30);
  const SkColor red = calmC(th.rec);
  const float r = ctlCorner(3);
  if (fPlays) c->drawRRect(SkRRect::MakeRectXY(q, r, r), fillP(withAlpha(red, fLight)));
  else {
    SkPaint p = lineP(red, 1);
    p.setAntiAlias(true);
    c->drawRRect(SkRRect::MakeRectXY(q.makeInset(0.5f, 0.5f), r, r), p);
  }
  const SkColor ink = !fPlays ? red : fLight > 0.6f ? inkOn(red) : th.ink;
  textAt(c, x, "Live", std::round(q.centerX() - textW(x, "Live", 12) / 2), q.centerY() + 4.5f, 12, ink, false, true);
  for (int i = 0, n = lamps(); i < n; ++i) {
    SkRect l = lamp(i);
    l.offset(0, q.top() - plate().top());
    c->drawRRect(SkRRect::MakeRectXY(l, r, r), fillP(withAlpha(th.ink, i == fBeat ? 1.f : 0.18f)));
  }
}

bool LivePlate::pointer(const PointerEvent& e, SkPoint) {
  if (e.kind == PointerEvent::Down) {
    const SkRect w = winRect(), q = plate();
    fS->liveMenu({w.left() + q.left() * winScale(), w.top() + q.bottom() * winScale() + 4});
  }
  return e.kind == PointerEvent::Down;
}

// ============================================================================================ the window's edge, the big word

LiveSigns::LiveSigns(ArrangeScreen* s) : fS(s) {
  place(this, 0, 0, 0, 0, -1, -1);
  outset = 0;
  for (View*& v : fSide) v = add<Side>(this);
  place(fSide[0], 0, 0, 0, -1, -1, kStrip);
  place(fSide[1], -1, kStrip, 0, kStrip, kStrip, -1);
  place(fSide[2], 0, -1, 0, 0, -1, kStrip);
  place(fSide[3], 0, kStrip, -1, kStrip, kStrip, -1);
  // the word: a box in the middle, its two free sides share what is left
  auto* mid = add<Word>(this);
  fBig = mid;
  place(mid, 0, -1, 0, -1, -1, 160);
  YGNodeStyleSetPositionPercent(mid->node(), YGEdgeTop, 40);
  mid->setHidden(true);
  setHidden(true);
}

void LiveSigns::show(bool on) {
  if (on == fOn) return;
  fOn = on;
  setHidden(!on);
  fT0 = -1;
  fIn = Tween::instant ? 1.f : 0.f;
  fWord = Tween::instant ? 1.f : 0.f;
  fBig->setHidden(!on || Tween::instant);
  if (on) {
    if (window()) window()->watchPointer(this);
    for (View* v : fSide) v->useOverlay();
    if (Tween::instant) moved(); else animate();
  }
  look();
}

void LiveSigns::stilled() {
  fIn = fWord = 1;
  fT0 = -1;
}

void LiveSigns::look() {
  const bool on = fOn && fS->liveLook().back;
  for (View* v : back) {
    const float a = on ? kBack : 1.f;
    if (v->alpha != a) { v->alpha = a; v->invalidate(); }
  }
  moved();
}

bool LiveSigns::tick(double now) {
  if (!fOn) return false;
  if (fT0 < 0) fT0 = now;
  const double t = now - fT0;
  fIn = easeInOut((float)std::clamp(t / kEdgeT, 0.0, 1.0));
  fWord = (float)std::clamp(t / kWordT, 0.0, 1.0);
  moved();
  fBig->overlayMoved();
  if (fWord < 1) return true;
  fBig->setHidden(true);
  return false;
}

void LiveSigns::moved() {
  if (!fOn || !window()) return;
  for (View* v : fSide) v->overlayMoved();
}

void LiveSigns::beatTo(double beat, bool playing) {
  if (!fOn) return;
  const song::LivePlay& L = fS->livePlay();
  const double a = L.partStart(), z = L.partEnd();
  const float to = z > a ? (float)std::clamp((beat - a) / (z - a), 0.0, 1.0) : 0;
  const std::string& e = fS->liveLook().edge;
  const bool fills = e == "bar" || e == "low", runs = fills || e == "runs";
  const float px = (fills ? 1 : 2) * (bounds().width() + (fills ? 0 : bounds().height())) * pixelScale();
  int bars = 0;
  if (const song::Song* S = fS->song(); S && z > a) bars = std::max(1, (int)std::lround((z - a) / std::max(0.25, S->sigs.pos(a + 1e-6).len)));
  const bool other = playing != fPlays || bars != fBars || (runs && std::lround(to * px) != std::lround(fAt * px));
  fBars = bars;
  fAt = to;
  fPlays = playing;
  if (other) moved();
}

SkRect LiveSigns::bar() const {
  const LiveLook& how = fS->liveLook();
  if (how.edge != "bar" && how.edge != "low") return SkRect::MakeEmpty();
  const float h = how.thick ? kBarThick : kBar, H = bounds().height();
  return how.edge == "low" ? SkRect::MakeLTRB(0, H - h, bounds().width(), H) : SkRect::MakeWH(bounds().width(), h);
}

void LiveSigns::drawEdge(SkCanvas* c, const Ctx& x) const {
  const LiveLook& how = fS->liveLook();
  if (how.edge == "none" || fIn <= 0) return;
  const SkColor red = withAlpha(calmC(x.th.rec), fPlays ? 1.f : 0.45f);
  const float w = how.thick ? kThick : kThin, W = bounds().width(), H = bounds().height();
  SkPaint p = lineP(red, w);
  p.setAntiAlias(true);
  if (how.edge == "bar" || how.edge == "low") {
    const SkColor pure = calmC(x.th.rec);
    const SkRRect win = SkRRect::MakeRectXY(SkRect::MakeWH(W, H), corner, corner);
    c->save();
    c->clipRRect(win, true);
    // in a window: a frame of one width all the way round, corners included
    if (corner > 0) {
      const float in = std::max(0.f, corner - kThin);
      SkPaint f = fillP(withAlpha(pure, fPlays ? 1.f : 0.55f));
      f.setAntiAlias(true);
      c->drawDRRect(win, SkRRect::MakeRectXY(SkRect::MakeWH(W, H).makeInset(kThin, kThin), in, in), f);
    }
    // the bar: what is left of the part is a dim track, what has played is full
    const SkRect b = bar();
    const float full = W * fIn;
    c->drawRect(SkRect::MakeLTRB(0, b.top(), full, b.bottom()), fillP(mix(pure, x.th.bg, 0.3f)));
    if (fPlays) c->drawRect(SkRect::MakeLTRB(0, b.top(), W * std::min(fIn, fAt), b.bottom()), fillP(pure));
    // a mark at each bar line, a wider one every four bars
    const float each = fBars > 0 ? W / (float)fBars : 0;
    for (int i = 1; i < fBars; ++i) {
      const bool four = i % 4 == 0;
      if (!four && each < 8) continue;
      const float at = std::round(each * (float)i), m = four ? 3.f : 1.f;
      if (at <= full) c->drawRect(SkRect::MakeXYWH(at - m / 2, b.top(), m, b.height()), fillP(x.th.bg));
    }
    // where the song is now: a white head, so the start of the next round is seen
    if (fPlays && fAt > 0 && fIn >= 1) c->drawRect(SkRect::MakeXYWH(std::clamp(W * fAt - 2, 0.f, W - 4), b.top(), 4, b.height()), fillP(SK_ColorWHITE));
    c->restore();
    return;
  }
  if (how.edge == "top") {
    const float half = W / 2 * fIn;
    c->drawRect(SkRect::MakeLTRB(W / 2 - half, 0, W / 2 + half, w), fillP(red));
    return;
  }
  if (how.edge == "corners") {
    const float n = 34 * fIn, s = how.thick ? kThick : 4.f, in = how.thick ? 2.f : 4.f;
    const SkPaint f = fillP(red);
    for (int k = 0; k < 4; ++k) {
      const bool right = k & 1, low = k & 2;
      const float cx = right ? W - in : in, cy = low ? H - in : in, dx = right ? -1.f : 1.f, dy = low ? -1.f : 1.f;
      SkRect a = SkRect::MakeLTRB(cx, cy, cx + dx * n, cy + dy * s), b = SkRect::MakeLTRB(cx, cy + dy * s, cx + dx * s, cy + dy * n);
      a.sort();
      c->drawRect(a, f);
      b.sort();
      if (n > s) c->drawRect(b, f);
    }
    return;
  }
  const SkRect r = SkRect::MakeWH(W, H).makeInset(w / 2, w / 2);
  const float k = std::max(0.f, corner - w / 2);
  const SkPath all = SkPathBuilder().addRRect(SkRRect::MakeRectXY(r, k, k), SkPathDirection::kCW, 0).detach();
  auto piece = [&](float to, SkColor col) {  // from the top left corner, clockwise
    if (to <= 0) return;
    p.setColor(col);
    p.setPathEffect(to >= 1 ? nullptr : SkTrimPathEffect::Make(0, to));
    c->drawPath(all, p);
  };
  if (how.edge == "line") { piece(fIn, red); return; }
  piece(fIn, withAlpha(red, fPlays ? 0.28f : 0.45f));
  if (fPlays) piece(std::min(fIn, fAt), red);
}

void LiveSigns::drawWord(SkCanvas* c, const Ctx& x, const SkRect& b) const {
  if (!wordShows()) return;
  const float a = fWord < 0.2f ? fWord / 0.2f : fWord < 0.6f ? 1.f : (1 - fWord) / 0.4f, s = 0.94f + 0.06f * std::min(1.f, fWord / 0.2f);
  const float w = textW(x, "Live", 110);
  c->translate(b.centerX(), b.centerY());
  c->scale(s, s);
  textAt(c, x, "Live", -w / 2, 38, 110, withAlpha(calmC(x.th.rec), a), false, true);
}

void LiveSigns::pointerAt(SkPoint win) {
  if (!fOn || !fS->liveLook().back) return;
  const View* row = nullptr;  // a whole row of buttons comes forward, not one button after the other
  for (View* v : back) if (!v->hidden() && v->winRect().makeOutset(6, 6).contains(win.x(), win.y())) row = v->parent();
  for (View* v : back) {
    const float a = row && v->parent() == row ? 1.f : kBack;
    if (v->alpha != a) { v->alpha = a; v->invalidate(); }
  }
}

// ============================================================================================ the arrangement's side

void ArrangeScreen::buildLiveSigns(View* root) {
  fLivePlate = fStatus->add<LivePlate>(this);
  fLiveSigns = root->add<LiveSigns>(this);
}

void ArrangeScreen::setLiveLook(const LiveLook& l) {
  if (l == fLiveLook) return;
  const bool size = l.big != fLiveLook.big;
  fLiveLook = l;
  if (fLiveSigns) fLiveSigns->look();
  if (fLivePlate) fLivePlate->invalidate();
  stageLookTo();
  if (size && fLiveRow) {
    fLiveRow->sync();
    fLiveCell->invalidate();
    wake();  // stepLiveScreen() gives the row its height
  }
}

// what can wait until the song is built further: the editing buttons over the tracks, and in the top row all but the songs
void ArrangeScreen::liveBackViews() {
  std::vector<View*> v;
  auto put = [&](View* k) { if (k && std::find(v.begin(), v.end(), k) == v.end()) v.push_back(k); };
  for (View* row : {fTools, fHeadTools}) if (row) for (auto& k : row->children()) put(k.get());
  if (userBar) put(userBar);
  for (auto& k : fBarControls) {
    View* own = k.view;
    while (own && own->parent() != fTopBar) own = own->parent();
    put(own);
  }
  for (View* was : fLiveSigns->back) if (std::find(v.begin(), v.end(), was) == v.end() && View::alive(was)) { was->alpha = 1; was->invalidate(); }
  fLiveSigns->back = std::move(v);
}

// whole bars until the waiting part takes over, or the playing one ends; 0 = nothing to count
int ArrangeScreen::stageBars() const {
  if (!fSong || !fPartPlay.on() || !playing()) return 0;
  const double left = fPartPlay.left() >= 0 && (fSong->partById(fPartPlay.waiting()) >= 0 || fPartPlay.songWaits()) ? fPartPlay.left() : fPartPlay.partEnd() - fPartPlay.now().beat;
  const double bar = std::max(0.25, fSong->sigs.pos(fPartPlay.now().beat + 1e-6).len);
  return left > 0 ? std::max(1, (int)std::ceil(left / bar - 1e-6)) : 0;
}

// the part that comes after this one: the waiting one, else the next in the song; "" = none
std::string ArrangeScreen::stageNext() const {
  if (!fSong || !fPartPlay.on()) return {};
  if (fPartPlay.songWaits() && !liveNext.name.empty()) return liveNext.name;
  if (const int i = fSong->partById(fPartPlay.waiting()); i >= 0) return fSong->sections[(size_t)i].name;
  const std::vector<int> order = fSong->partOrder();
  for (size_t n = 0; n + 1 < order.size(); ++n)
    if (fSong->sections[(size_t)order[n]].id == fPartPlay.part() && !fSong->sections[(size_t)order[n + 1]].side) return fSong->sections[(size_t)order[n + 1]].name;
  return {};
}

// once a beat: the waiting part's button and its mark in the ruler blink, the countdown changes its number once a bar
void ArrangeScreen::stageBeatTo(double beat, bool playing) {
  float blink = 1;
  if (playing && !Tween::instant && beat - std::floor(beat) >= 0.5) blink = 0;
  const int bars = fLiveLook.count || stageLook.parts ? stageBars() : 0;
  const std::string next = stageNext();
  const bool waits = !fPartPlay.waiting().empty();
  if (bars != fStageBars || next != fStageNext) {
    fStageBars = bars;
    fStageNext = next;
    if (fLiveCell) fLiveCell->invalidate();
    if (stageLook.parts && waits && fLiveRow) fLiveRow->partChanged(fPartPlay.waiting());
  }
  if (blink != fStageBlink) {
    fStageBlink = blink;
    if (stageLook.parts && waits) {
      if (fLiveRow) fLiveRow->partChanged(fPartPlay.waiting());
      if (sectionRow && !sectionRow->hidden() && fSong) if (const int i = fSong->partById(fPartPlay.waiting()); i >= 0) sectionRow->invalidate(sectionRow->sectionRect(i));
    }
  }
}

std::string ArrangeScreen::liveSays() const {
  if (!fSong || !fPartPlay.on()) return {};
  if (!playing()) return "ready";
  const double beat = fPartPlay.now().beat, left = fPartPlay.left();
  const auto at = fSong->sigs.pos(beat + 1e-6);
  const double bar = std::max(0.25, at.len), one = at.sig ? 4.0 / at.sig->d : 1.0;
  auto count = [&](double beats, bool words) {
    const bool bars = beats > bar + 1e-6 || words;
    const int n = std::max(1, (int)std::ceil(beats / (bars ? bar : one) - 1e-6));
    return std::to_string(n) + (bars ? n == 1 ? " bar" : " bars" : "");
  };
  const int next = fSong->partById(fPartPlay.waiting()), now = fSong->partById(fPartPlay.part());
  if (left >= 0 && fPartPlay.songWaits() && !liveNext.name.empty()) return liveNext.name + " in " + count(left, false);
  if (left >= 0 && next >= 0) return fSong->sections[(size_t)next].name + " in " + count(left, false);
  const std::string in = count(std::max(0.0, fPartPlay.partEnd() - beat), true) + " left";
  return now < 0 ? in : fSong->sections[(size_t)now].name + ", " + in;
}

TabTool ArrangeScreen::liveTitle() {
  TabTool t{"Live"};
  t.dot = [this] { return playing() ? 2 : 1; };
  t.live = [this] { return fLiveSaid.empty() ? std::string("Live") : "Live  " + fLiveSaid; };
  t.wide = 176;
  t.briefAt = 4;
  t.brief = 116;  // the red dot stands for the word
  t.briefLive = [this] { return fLiveSaid.empty() ? std::string("Live") : fLiveSaid; };
  t.goes = 10;
  t.there = [this] { return fPartPlay.on(); };
  t.tip = "Live is on: the part that plays, or the next one. Click: Live's menu";
  t.run = [this] { if (window()) liveMenu(window()->pointerPos()); };
  return t;
}

void drawStageTake(SkCanvas* c, const SkRect& r) {
  c->save();
  c->clipRect(r);
  c->drawRect(r, fillP(SkColorSetARGB(150, 216, 64, 74)));  // colour: the red of a recording is the same in every theme
  SkPaint stripe = fillP(SkColorSetARGB(200, 150, 24, 36));  // colour: as above, darker
  stripe.setAntiAlias(true);
  stripe.setStyle(SkPaint::kStroke_Style);
  stripe.setStrokeWidth(7);
  const SkRect seen = c->getLocalClipBounds();
  // the stripes stand still on the song: they are laid from the take's left edge, so a frame only adds to their right
  for (float x = r.left(); x < std::min(seen.right(), r.right()) + r.height(); x += 18)
    if (x >= seen.left()) c->drawLine(x, r.top(), x - r.height(), r.bottom(), stripe);
  c->restore();
}

// the pieces of the stage look follow Live and the switches. Only a change paints anything again
void ArrangeScreen::stageLookTo() {
  const bool on = fPartPlay.on();
  const LiveLook& l = fLiveLook;
  const StageLook to{on && l.parts, on && l.clips, on && l.tracks, on && l.lines, on && l.dials};
  double from = 0;
  const bool rec = to.tracks && takeRunning && takeRunning(from);
  const bool was = stageLook.parts == to.parts && stageLook.clips == to.clips && stageLook.tracks == to.tracks && stageLook.lines == to.lines && stageLook.dials == to.dials;
  if (window()) window()->bigNotes = on && l.warn;
  if (was && rec == fStageRec) return;
  stageLook = to;
  fStageRec = rec;
  if (fSong) updateRows();  // the Master row is taller on stage (MX5)
  if (fHeaders) { fHeaders->placeMeters(); fHeaders->invalidate(); }
  if (fTimeline) { fTimeline->dropPictures(); fTimeline->invalidate(); }
  if (fLiveRow) fLiveRow->invalidate();
  if (fLiveCell) fLiveCell->invalidate();
  if (stageWin) stageWin->hands();
  if (sectionRow && !sectionRow->hidden()) sectionRow->invalidate();
}

void ArrangeScreen::liveSignsTo(double beat, bool playing) {
  if (!fLiveSigns) return;
  const bool on = fPartPlay.on();
  if (on != fLiveSeen) {
    fLiveSeen = on;
    songGridStage = on;
    invalidate();  // the grid changes with it
    liveBackViews();
    fLivePlate->show(on);
    fLiveSigns->show(on);
    if (onLiveOn) onLiveOn(on);
    if (fMixer) fMixer->liveTitle(true);
    if (fPiano) fPiano->liveTitle(true);
  }
  stageLookTo();
  if (!on) return;
  stageBeatTo(beat, playing);
  fLivePlate->beatTo(beat, playing);
  fLiveSigns->beatTo(beat, playing);
  if (std::string s = liveSays(); s != fLiveSaid) {
    fLiveSaid = std::move(s);
    if (fMixer) fMixer->liveTitle(false);
    if (fPiano) fPiano->liveTitle(false);
  }
}

}  // namespace fn::ui
