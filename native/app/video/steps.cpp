// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see steps.h.
#include "video/steps.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/tempo_row.h"
#include "core/app_core.h"
#include "core/ui/face_button.h"
#include "video/icons.h"
#include "yoga/Yoga.h"

namespace fn::video {
using namespace ui;
namespace {
const char* kNames[kSteps] = {"Film", "Moments", "Tempo", "Sounds", "Level", "Export"};
const char* kTips[kSteps] = {"Film and its cuts", "Mark what music has to meet", "Find the tempo whose beats fall on the moments",
                             "Sounds film asks for", "How loud it has to be", "Put mix into film"};
constexpr float kLineH = 44, kDisc = 18, kCut = 110;

// a button with one of our pictures before its word
class PicButton : public Button {
 public:
  PicButton(std::function<void(SkCanvas*, const SkRect&, SkColor)> pic, const std::string& word, std::function<void()> f, std::function<SkColor(const Theme&)> col = {})
      : Button(word, std::move(f)), fPic(std::move(pic)), fCol(std::move(col)) {
    height(26);
    shrink(0);
    YGNodeStyleSetPadding(node(), YGEdgeLeft, 28);
    YGNodeStyleSetPadding(node(), YGEdgeRight, 10);
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    Button::paint(c, x);
    fPic(c, SkRect::MakeXYWH(8, bounds().height() / 2 - 7.5f, 15, 15), !enabled() ? x.th.dis : on() ? x.th.onAccent : fCol ? fCol(x.th) : x.th.lab);
  }

 private:
  std::function<void(SkCanvas*, const SkRect&, SkColor)> fPic;
  std::function<SkColor(const Theme&)> fCol;
};
std::function<void(SkCanvas*, const SkRect&, SkColor)> pic(Pic p) { return [p](SkCanvas* c, const SkRect& r, SkColor k) { drawIcon(c, p, r, k); }; }
std::function<void(SkCanvas*, const SkRect&, SkColor)> pic(Kind p) { return [p](SkCanvas* c, const SkRect& r, SkColor k) { drawIcon(c, p, r, k); }; }
std::function<void(SkCanvas*, const SkRect&, SkColor)> pic(Sound p) { return [p](SkCanvas* c, const SkRect& r, SkColor k) { drawIcon(c, p, r, k); }; }
std::function<void(SkCanvas*, const SkRect&, SkColor)> pic(Step p) { return [p](SkCanvas* c, const SkRect& r, SkColor k) { drawIcon(c, p, r, k); }; }

class Rule : public View {  // an upright line between two groups
 public:
  Rule() { width(1).height(22).shrink(0); outset = 0; }
  void paint(SkCanvas* c, const Ctx& x) override { c->drawRect(bounds(), fillP(x.th.line)); }
};
std::string one(double v, const char* f = "%.1f") { char t[32]; std::snprintf(t, sizeof t, f, v); return t; }
}  // namespace

// ============================================================================================ the tabs of the steps

class StepLine : public View {
 public:
  explicit StepLine(Scorer& s) : fS(s) { height(kLineH); shrink(0); outset = 0; }
  float cell() const { return std::round((bounds().width() - kCut) / kSteps); }  // the new cut stands apart at the right
  SkRect tab(int i) const { return SkRect::MakeXYWH(cell() * (float)i, 0, cell(), kLineH); }
  SkPoint mid(int i) const { return {tab(i).centerX(), kLineH / 2}; }
  SkRect cutRect() const { return SkRect::MakeXYWH(bounds().width() - kCut + 8, 9, kCut - 16, 26); }
  int at(SkPoint p) const {
    if (cutRect().contains(p.x(), p.y())) return kSteps;
    const int q = (int)(p.x() / cell());
    return p.x() >= 0 && q < kSteps ? q : -1;
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const int now = (int)fS.step;
    c->drawRect(bounds(), fillP(t.panel));
    for (int i = 0; i < kSteps; ++i) {
      const SkRect r = tab(i);
      const StepState s = fS.state((Step)i);
      const bool on = i == now, hot = i == fHot;
      if (on || hot) c->drawRect(r, fillP(on ? t.panel2 : mix(t.panel2, t.panel, 0.5f)));
      c->drawRect(SkRect::MakeXYWH(r.right() - 1, 0, 1, kLineH), fillP(t.line));
      if (on) c->drawRect(SkRect::MakeXYWH(r.left(), kLineH - 2, r.width() - 1, 2), fillP(t.accent));
      // its number, or that it is done; a small dot says that something in it still waits
      const SkPoint m{r.left() + 21, kLineH / 2};
      const SkColor face = on ? t.accentFill : s == StepState::Done ? t.ok : mix(t.ink, t.panel, 0.14f);
      c->drawCircle(m, kDisc / 2, fillP(face));
      if (s == StepState::Done && !on) drawIcon(c, Pic::Tick, SkRect::MakeXYWH(m.x() - 6, m.y() - 6, 12, 12), inkOn(t.ok));
      else { const std::string n = std::to_string(i + 1); textAt(c, x, n, m.x() - textW(x, n, 11) / 2, m.y() + 4, 11, on ? t.onAccent : t.lab, false, true); }
      if (s == StepState::Asks) { c->drawCircle(m.x() + 8, m.y() - 8, 4.5f, fillP(on || hot ? t.panel2 : t.panel)); c->drawCircle(m.x() + 8, m.y() - 8, 3.2f, fillP(t.warn)); }
      else if (s == StepState::Done && on) { c->drawCircle(m.x() + 8, m.y() + 7, 5.5f, fillP(t.panel2)); c->drawCircle(m.x() + 8, m.y() + 7, 4.5f, fillP(t.ok)); drawIcon(c, Pic::Tick, SkRect::MakeXYWH(m.x() + 5, m.y() + 4, 6, 6), inkOn(t.ok)); }
      drawIcon(c, (Step)i, SkRect::MakeXYWH(r.left() + 38, kLineH / 2 - 8, 16, 16), on ? t.accent : t.lab);
      const std::string n = kNames[i], k = fS.count((Step)i);
      const float w = textW(x, n, 12.5f), l = r.left() + 61, kw = textW(x, k, 11);
      if (l + w + 6 < r.right()) {
        textAt(c, x, n, l, kLineH / 2 + 4.5f, 12.5f, on ? t.ink : t.lab, false, on);
        if (!k.empty() && l + w + 12 + kw + 10 < r.right()) textAt(c, x, k, r.right() - 11 - kw, kLineH / 2 + 4, 11, t.mut);
      }
    }
    c->drawRect(SkRect::MakeXYWH(cell() * kSteps, kLineH - 1, bounds().width(), 1), fillP(t.line));
    const SkRect r = cutRect();
    const bool can = fS.sc.on && !fS.comparing();
    SkPaint p = lineP(fHot == kSteps && can ? t.mut : t.line, 1);
    p.setAntiAlias(true);
    c->drawRoundRect(r.makeInset(0.5f, 0.5f), ctlCorner(4), ctlCorner(4), p);
    drawIcon(c, Pic::Scissors, SkRect::MakeXYWH(r.left() + 10, r.top() + 6, 14, 14), can ? t.lab : t.dis);
    textAt(c, x, fS.comparing() ? std::to_string((int)std::lround(fS.compared() * 100)) + " %" : "New cut", r.left() + 30, r.top() + 17, 11, can ? t.lab : t.dis);
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (e.kind == PointerEvent::Move) { const int h = at(p); if (h != fHot) { fHot = h; invalidate(); } return true; }
    if (e.kind != PointerEvent::Down) return true;
    if (e.button == 1) { openMenu(*window(), fS.menu(""), {winRect().left() + p.x(), winRect().top() + p.y()}); return true; }
    const int i = at(p);
    if (i == kSteps) fS.newCut();
    else if (i >= 0) {
      if ((Step)i == fS.step && fS.tools) { fS.tools = false; fS.changed(); }  // the open one again: its tools fold away
      else fS.setStep((Step)i);
    }
    return true;
  }
  void hoverChanged() override { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }
  std::string hintAt(SkPoint p) const override {
    const int i = at(p);
    return i < 0 ? "" : i == kSteps ? "Another version of film: Moments and sounds move to their new places" : kTips[i];
  }

 private:
  Scorer& fS;
  int fHot = -1;
};

// ============================================================================================ the tools of a step

Steps::Steps(Scorer& s) : fS(s) {
  outset = 0;
  coversMeters = true;
  fLine = add<StepLine>(s);
  fTools = add<View>();
  build();
}
Steps::~Steps() = default;

std::string Steps::form() const {
  const Score& sc = fS.sc;
  std::string f = std::to_string((int)fS.step) + (fS.tools ? "t" : "-") + (sc.on ? "f" : "-") + (fS.missing() ? "m" : "-") + (sc.sound ? "s" : "-");
  if (fS.step == Step::Moments) { const int i = sc.moment(fS.picked); f += i < 0 ? "" : fS.picked + (sc.moments[(size_t)i].must ? "!" : "") + kindId(sc.moments[(size_t)i].kind) + sc.moments[(size_t)i].name; f += fS.drawMood ? "d" : ""; }
  if (fS.step == Step::Sounds) { f += sc.room ? "r" : ""; const int i = sc.need(fS.picked); f += i < 0 ? "" : fS.picked + (sc.needs[(size_t)i].done ? "!" : "") + sc.needs[(size_t)i].name; }
  if (fS.step == Step::Level) f += one(sc.lufs);
  if (fS.step == Step::Export) f += fS.exporting() ? "x" : "";
  return f;
}
void Steps::refresh() {
  if (form() != fForm) animate();  // not now: the button that was pressed may be one of them
  else for (auto& f : fLive) f();
  fLine->invalidate();
  if (fList) fList->invalidate();
  if (fEach) fEach->invalidate();
}
bool Steps::tick(double) {
  if (form() != fForm) build();
  return false;
}
SkRect Steps::stepRect(int i) const {
  const SkPoint m = fLine->mid(i);
  const SkRect w = fLine->winRect();
  return SkRect::MakeXYWH(w.left() + m.x() - 10, w.top() + m.y() - 10, 20, 20);
}

SkRect Steps::tabRect(int i) const {
  const SkRect r = fLine->tab(i), w = fLine->winRect();
  const float k = fLine->winScale();
  return SkRect::MakeXYWH(w.left() + r.left() * k, w.top() + r.top() * k, r.width() * k, r.height() * k);
}

void Steps::build() {
  fForm = form();
  fLive.clear();
  fList = nullptr;
  fEach = nullptr;
  fTools->clearChildren();
  fTools->setHidden(!fS.tools);
  if (!fS.tools) { relayout(); return; }
  View* row = fTools->add<View>();
  row->row().wrap().alignItems(1).gap(8).padding(4, 14);
  YGNodeStyleSetPadding(row->node(), YGEdgeBottom, 10);
  row->justify(1);
  auto say = [&](View* to, const std::string& t, Label::Role r = Label::Mut) { Label* l = to->add<Label>(t, 1, r); l->lines(1); return l; };
  auto live = [&](Label* l, std::function<std::string()> f) { l->setText(f()); fLive.push_back([l, f] { if (const std::string t = f(); t != l->text()) l->setText(t); }); };
  Scorer* s = &fS;
  Score& sc = fS.sc;

  if (!sc.on) {
    row->add<PicButton>(pic(Pic::Film), "Add film…", [s] { s->choose(); });
    say(row, "or drop one on the song. Film stays, music moves.");
    row->add<Rule>();
    row->add<PicButton>(pic(Pic::Eye), "Practice film", [s] { s->practice(); })->tip = "16 seconds to try all of it with";
    relayout();
    return;
  }
  switch (fS.step) {
    case Step::Film: {
      say(row, sc.name, Label::Ink);
      char t[96];
      std::snprintf(t, sizeof t, "%s · %d × %d · %.5g frames a second", sc.clock(sc.dur).c_str(), sc.w, sc.h, sc.fps);
      if (!fS.missing()) say(row, t);
      row->add<PicButton>(pic(Pic::Film), fS.missing() ? "Find film…" : "Other film…", [s] { s->choose(); });
      row->add<Rule>();
      row->add<PicButton>(pic(Kind::Cut), "Find cuts", [s] { s->searchCuts(); })->setEnabled(!fS.missing());
      live(say(row, ""), [s] {
        const double p = s->film() ? s->film()->cutsProgress() : -1;
        if (p >= 0 && p < 1) return std::to_string((int)std::lround(p * 100)) + " %";
        return s->sc.cuts.empty() ? std::string("no cuts yet") : std::to_string(s->sc.cuts.size() + 1) + " shots";
      });
      row->add<Rule>();
      if (sc.sound && !fS.missing()) row->add<PicButton>(pic(Sound::Speech), "Add film's sound", [s] { s->addSound(); })->tip = "Its speech and sounds on a track of its own, which stays with film";
      row->add<PicButton>(pic(Pic::Lock), "Film starts here", [s] { s->startHere(); })->tip = "Film begins at playhead";
      break;
    }
    case Step::Moments: {
      const int i = sc.moment(fS.picked);
      say(row, i < 0 ? "Add here" : "Kind");
      for (int k = 0; k < kKinds; ++k) {
        auto* b = row->add<PicButton>(pic((Kind)k), kindName((Kind)k), [s, k] {
          const int i = s->sc.moment(s->picked);
          if (i < 0) { s->addMoment((Kind)k, s->now()); return; }
          Moment m = s->sc.moments[(size_t)i];
          m.kind = (Kind)k;
          if (m.kind == Kind::Silence && m.len <= 0) m.len = 1;
          s->setMoment(m, "Kind of moment");
        }, [k](const Theme& t) { return kindCol(t, (Kind)k); });
        b->glows = false;
        if (i >= 0) b->setOn((int)sc.moments[(size_t)i].kind == k);
      }
      row->add<Rule>();
      if (i >= 0) {
        const std::string id = fS.picked;
        auto* n = row->add<TextField>(sc.moments[(size_t)i].name, "Name", 120);
        n->onEnter = [s, id](const std::string& t) { if (const int q = s->sc.moment(id); q >= 0) { Moment m = s->sc.moments[(size_t)q]; m.name = t; s->setMoment(m, "Name moment"); } };
        auto* must = row->add<FaceButton>(FaceButton::Tick, "", "Must land", [s, id] { if (const int q = s->sc.moment(id); q >= 0) { Moment m = s->sc.moments[(size_t)q]; m.must = !m.must; s->setMoment(m, m.must ? "Must land" : "Nice to land"); } });
        must->setOn(sc.moments[(size_t)i].must);
        must->tip = "A beat has to fall on it. The others are nice to have";
        row->add<PicButton>(pic(Pic::Riser), "Riser to here", [s, id] { s->riser(id, 8); })->tip = "A sound that grows for two bars and ends on this moment";
        row->add<PicButton>(pic(Pic::Bin), "Delete", [s, id] { s->remove(id); });
      } else {
        row->add<PicButton>(pic(Kind::Cut), "From cuts", [s] { s->momentsFromCuts(); })->setEnabled(!sc.cuts.empty());
        auto* d = row->add<PicButton>(pic(Pic::Curve), "Mood line", [s] { s->drawMood = !s->drawMood; s->changed(); });
        d->setOn(fS.drawMood);
        d->tip = "Draw how full the music should be along the film";
        say(row, "Press M while film runs");
      }
      break;
    }
    case Step::Tempo: {
      row->justify(0);
      View* L = row->add<View>();
      L->width(330).gap(8).shrink(0);
      View* a = L->add<View>();
      a->row().alignItems(1).gap(8);
      auto* go = a->add<PicButton>(pic(Step::Tempo), "Find tempo", [s] { s->search(); });
      go->setEnabled(!sc.moments.empty() || !sc.cuts.empty());
      auto* lo = a->add<NumberField>(fS.ask.lo, 30, 300, "", 0);
      say(a, "to");
      auto* hi = a->add<NumberField>(fS.ask.hi, 30, 300, "BPM", 0);
      lo->step = hi->step = 1;
      lo->width(52); hi->width(76);
      lo->onChange = [s](double v) { s->ask.lo = std::min(v, s->ask.hi - 1); };
      hi->onChange = [s](double v) { s->ask.hi = std::max(v, s->ask.lo + 1); };
      View* b = L->add<View>();
      b->row().alignItems(1).gap(8);
      auto* bars = b->add<FaceButton>(FaceButton::Tick, "", "Musts on bars", nullptr);
      bars->setOn(fS.ask.bars);
      bars->onClick = [s, bars] { s->ask.bars = !s->ask.bars; bars->setOn(s->ask.bars); s->search(); };
      auto* cuts = b->add<FaceButton>(FaceButton::Tick, "", "Cuts count too", nullptr);
      cuts->setOn(fS.withCuts);
      cuts->onClick = [s, cuts] { s->withCuts = !s->withCuts; cuts->setOn(s->withCuts); s->search(); };
      View* d = L->add<View>();
      d->row().alignItems(1).gap(8);
      d->add<PicButton>(pic(Pic::Curve), "Bend so musts land", [s] { s->bend(); })->tip = "Small changes of tempo, 6 % at most, so that every must falls on its beat exactly";
      d->add<PicButton>(pic(Pic::Lock), "Straight", [s] { s->straight(); })->tip = "One tempo all the way";
      live(say(L, ""), [s] {
        int land = 0, musts = 0;
        for (const Moment& m : s->sc.moments) if (m.must) { ++musts; land += std::fabs(s->offBeat(m)) <= kLands; }
        if (!musts) return std::string("Mark moments that must land first");
        return std::to_string(land) + " of " + std::to_string(musts) + (musts == 1 ? " must lands now" : " musts land now");
      });
      View* M = row->add<View>();
      M->grow().gap(6);
      YGNodeStyleSetMinWidth(M->node(), 300);
      fList = M->add<FitList>(fS);
      fEach = M->add<EachList>(fS);
      View* N = row->add<View>();
      N->width(268).gap(5).shrink(0);
      View* h = N->add<View>();
      h->row().alignItems(1).gap(8);
      say(h, "For editor", Label::Ink);
      auto* copy = h->add<Button>("Copy", [s] { s->copyNotes(); });
      copy->tip = "Frames to move each cut that nearly meets a beat. They are in the cue sheet, too";
      for (size_t k = 0; k < 3; ++k)
        live(say(N, ""), [s, k, copy] {
          const auto L = s->editNotes();
          if (!k) copy->setHidden(L.empty());
          if (k < L.size()) return s->say(L[k]);
          return std::string(k || !L.empty() ? "" : s->sc.cuts.empty() ? "No cuts found yet" : "No cut needs moving");
        });
      break;
    }
    case Step::Sounds: {
      const int i = sc.need(fS.picked);
      if (i < 0) {
        say(row, "Add to this shot");
        for (int k = 0; k < kSounds; ++k)
          row->add<PicButton>(pic((Sound)k), soundName((Sound)k), [s, k] { const double t = std::clamp(s->now(), 0.0, s->sc.dur); s->addNeed((Sound)k, s->sc.shotStart(t), s->sc.shotEnd(t)); }, [k](const Theme& t) { return soundCol(t, (Sound)k); });
        row->add<Rule>();
        row->add<PicButton>(pic(Pic::Lock), "Make tracks", [s] { s->makeTracks(); })->tip = "A track for effects, foley, ambience and speech. Their clips stay with film when the tempo changes";
        auto* room = row->add<FaceButton>(FaceButton::Tick, "", "Room for speech", nullptr);
        room->setOn(sc.room);
        room->onClick = [s] { s->setRoom(!s->sc.room); };
        room->tip = "Music goes down 4 dB where Speech is marked";
      } else {
        const std::string id = fS.picked;
        say(row, soundName(sc.needs[(size_t)i].kind), Label::Ink);
        auto* n = row->add<TextField>(sc.needs[(size_t)i].name, "What is heard", 170);
        n->onEnter = [s, id](const std::string& t) { if (const int q = s->sc.need(id); q >= 0) { Need m = s->sc.needs[(size_t)q]; m.name = t; s->setNeed(m, "Name sound"); } };
        auto* done = row->add<FaceButton>(FaceButton::Tick, "", "Done", [s, id] { if (const int q = s->sc.need(id); q >= 0) { Need m = s->sc.needs[(size_t)q]; m.done = !m.done; s->setNeed(m, m.done ? "Sound done" : "Sound open"); } });
        done->setOn(sc.needs[(size_t)i].done);
        row->add<PicButton>(pic(Pic::Bin), "Delete", [s, id] { s->remove(id); });
      }
      break;
    }
    case Step::Level: {
      struct T { const char* name; double lufs; const char* tip; };
      static const T kT[] = {{"Web", -14, "Video sites turn louder films down to about this"},
                             {"TV", -23, "European television (EBU R 128)"},
                             {"TV US", -24, "American television (ATSC A/85)"},
                             {"Streaming", -27, "Streaming films, measured on speech"},
                             {"Cinema", 0, "No target: it is mixed by ear at a fixed volume"}};
      say(row, "For");
      ChoiceBox* box = row->add<ChoiceBox>(2.f);
      for (const T& t : kT) {
        auto* b = box->add<FaceButton>(FaceButton::Choice, "", t.name, [s, v = t.lufs] { s->setLufs(v); });
        b->setOn(std::fabs(sc.lufs - t.lufs) < 0.05);
        b->tip = t.tip;
      }
      say(row, sc.lufs < 0 ? one(sc.lufs, "%.0f") + " LUFS. The export comes out at it" : "Export keeps your level", Label::Ink);
      row->add<Rule>();
      row->add<PicButton>(pic(Step::Level), "Loudness window", [s] { s->app().arrangement()->toggleLoudness(); });
      break;
    }
    case Step::Export: {
      auto* b = row->add<PicButton>(pic(Step::Export), "Put mix into film…", [s] { s->exportFilm(); });
      b->setEnabled(!fS.exporting() && !fS.missing());
      b->tip = "The picture is copied as it is, only the sound is new";
      if (fS.exporting()) live(say(row, "", Label::Ink), [s] { return std::to_string((int)std::lround(s->exported() * 100)) + " %"; });
      row->add<Rule>();
      row->add<PicButton>(pic(Sound::Music), "Stems…", [s] { s->app().fileServices().openExport(true); });
      row->add<PicButton>(pic(Kind::Title), "Cue sheet…", [s] { s->cueSheet(); })->tip = "A list of the music with its times, as television asks for it";
      break;
    }
  }
  relayout();
}

// ============================================================================================ the tempos that fit

SkRect FitList::chip(int i) const {
  const float w = std::min(132.f, std::floor((bounds().width() + 4) / (float)std::max<size_t>(1, fS.fits.size())));
  return SkRect::MakeXYWH(w * (float)i, 0, w - 4, kLine);
}
void FitList::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  if (fS.fits.empty()) {
    emptyLine(c, x, fS.sc.moments.empty() ? "Mark moments first" : "Press Find tempo", bounds(), kLine / 2 + 4);
    return;
  }
  const song::Song* S = fS.app().arrangement()->song();
  for (int i = 0; i < (int)fS.fits.size(); ++i) {
    const FitRow& r = fS.fits[(size_t)i];
    const SkRect q = chip(i);
    const bool now = S && std::fabs(S->bpm - r.bpm) < 0.005 && !S->tempo.on(), all = r.musts && r.land == r.musts;
    c->drawRoundRect(q, ctlCorner(4), ctlCorner(4), fillP(now ? t.accentFill : i == fHot ? mix(t.panel2, t.ink, 0.9f) : t.panel2));
    textAt(c, x, bpmText(r.bpm), q.left() + 9, q.centerY() + 4.5f, 12, now ? t.onAccent : t.ink, true, now);
    if (r.musts) {
      const std::string s = std::to_string(r.land) + "/" + std::to_string(r.musts);
      if (const float w = textW(x, s, 11); q.width() > 74 + w) textAt(c, x, s, q.right() - 8 - w, q.centerY() + 4, 11, now ? t.onAccent : all ? t.ok : t.lab);
    }
  }
}
bool FitList::pointer(const PointerEvent& e, SkPoint p) {
  int at = -1;
  for (int i = 0; i < (int)fS.fits.size(); ++i) if (chip(i).contains(p.x(), p.y())) at = i;
  if (e.kind == PointerEvent::Move) { if (at != fHot) { fHot = at; invalidate(); } return true; }
  if (e.kind != PointerEvent::Down || e.button) return false;
  if (at >= 0) fS.take(fS.fits[(size_t)at].bpm);
  return true;
}
void FitList::hoverChanged() { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }
std::string FitList::hintAt(SkPoint) const { return fS.fits.empty() ? "" : "Click a tempo to take it · How many musts land on its beats"; }

// ============================================================================================ how each moment falls

int EachList::cols() const { return std::clamp((int)(bounds().width() / 240), 1, 4); }
std::vector<int> EachList::shown() const {  // all of them, or when there is no room the musts and what comes closest to a beat
  const auto& M = fS.sc.moments;
  std::vector<int> L;
  for (int i = 0; i < (int)M.size(); ++i) L.push_back(i);
  const size_t room = (size_t)(cols() * kRows);
  if (L.size() <= room) return L;
  std::stable_sort(L.begin(), L.end(), [&](int a, int b) {
    if (M[(size_t)a].must != M[(size_t)b].must) return M[(size_t)a].must;
    return std::fabs(fS.offBeat(M[(size_t)a])) < std::fabs(fS.offBeat(M[(size_t)b]));
  });
  L.resize(room - 1);  // the last place says how many more there are
  std::sort(L.begin(), L.end());
  return L;
}
SkRect EachList::cellRect(int n) const {
  const float w = bounds().width() / (float)cols();
  return SkRect::MakeXYWH(w * (float)(n % cols()), kLine * (float)(n / cols()), w - 6, kLine - 3);
}
void EachList::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  const std::vector<int> L = shown();
  if (L.empty()) { emptyLine(c, x, "Each moment will show how far it is from a beat", bounds(), kLine / 2 + 4); return; }
  for (int n = 0; n < (int)L.size(); ++n) {
    const Moment& m = fS.sc.moments[(size_t)L[(size_t)n]];
    const SkRect r = cellRect(n);
    const double off = fS.offBeat(m), a = std::fabs(off);
    const SkColor how = a <= kLands ? t.ok : a <= kClose ? t.warn : t.over;
    const bool on = m.id == fS.picked;
    c->drawRoundRect(r, ctlCorner(4), ctlCorner(4), fillP(on || n == fHot ? mix(t.panel2, t.ink, on ? 0.86f : 0.92f) : t.panel2));
    if (on) { SkPaint p = lineP(t.accent, 1); p.setAntiAlias(true); c->drawRoundRect(r.makeInset(0.5f, 0.5f), ctlCorner(4), ctlCorner(4), p); }
    drawIcon(c, m.kind, SkRect::MakeXYWH(r.left() + 7, r.centerY() - 7, 14, 14), kindCol(t, m.kind));
    char ms[32];
    std::snprintf(ms, sizeof ms, "%.0f ms %s", a, off > 0 ? "late" : "early");
    const std::string say = a <= kLands ? "lands" : ms, name = m.name.empty() ? std::string(kindName(m.kind)) + " " + fS.sc.clock(m.s) : m.name;
    const float sw = 66, sx = r.right() - 6 - sw, bw = std::clamp(r.width() * 0.2f, 30.f, 60.f), bx = sx - 6 - bw, nx = r.left() + 27;
    c->save();
    c->clipRect(SkRect::MakeLTRB(nx, r.top(), bx - 5, r.bottom()));
    textAt(c, x, name, nx, r.centerY() + 4, 11, m.must ? t.ink : t.lab, false, m.must);  // a must is written strong
    c->restore();
    // where it falls: the beat is the line in the middle
    c->drawRect(SkRect::MakeXYWH(bx, r.centerY() - 1.5f, bw, 3), fillP(withAlpha(t.ink, 0.14f)));
    c->drawRect(SkRect::MakeXYWH(std::round(bx + bw / 2), r.centerY() - 5, 1, 10), fillP(withAlpha(t.ink, 0.4f)));
    c->drawCircle(bx + bw * (float)std::clamp(0.5 + off / 240, 0.04, 0.96), r.centerY(), m.must ? 4.f : 3.f, fillP(how));
    textAt(c, x, say, r.right() - 7 - textW(x, say, 10.5f), r.centerY() + 4, 10.5f, how);
  }
  if (const size_t more = fS.sc.moments.size() - L.size()) textAt(c, x, "and " + std::to_string(more) + " more on film", cellRect((int)L.size()).left() + 8, cellRect((int)L.size()).centerY() + 4, 11, t.mut);
}
bool EachList::pointer(const PointerEvent& e, SkPoint p) {
  const std::vector<int> L = shown();
  int at = -1;
  for (int n = 0; n < (int)L.size(); ++n) if (cellRect(n).contains(p.x(), p.y())) at = n;
  if (e.kind == PointerEvent::Move) { if (at != fHot) { fHot = at; invalidate(); } return true; }
  if (e.kind != PointerEvent::Down) return false;
  if (at < 0) return true;
  const Moment m = fS.sc.moments[(size_t)L[(size_t)at]];
  fS.pick(m.id);
  if (e.button == 1) { openMenu(*window(), fS.menu(m.id), {winRect().left() + p.x(), winRect().top() + p.y()}); return true; }
  if (!fS.playing()) fS.go(m.s);
  return true;
}
void EachList::hoverChanged() { if (!hovered() && fHot >= 0) { fHot = -1; invalidate(); } }

}  // namespace fn::video
