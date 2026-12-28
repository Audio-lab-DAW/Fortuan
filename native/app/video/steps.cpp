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
constexpr float kLineH = 58, kDisc = 32;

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

// ============================================================================================ the line of steps

class StepLine : public View {
 public:
  explicit StepLine(Scorer& s) : fS(s) { height(kLineH); shrink(0); outset = 0; }
  float room() const { return bounds().width() - 110; }  // the new cut stands apart at the right
  float cell() const { return std::min(150.f, room() / kSteps); }
  float left() const { return std::round((room() - cell() * kSteps) / 2); }
  SkPoint mid(int i) const { return {std::round(left() + cell() * ((float)i + 0.5f)), 4 + kDisc / 2}; }
  SkRect cutRect() const { return SkRect::MakeXYWH(bounds().width() - 104, 15, 94, 26); }
  int at(SkPoint p) const {
    if (cutRect().contains(p.x(), p.y())) return kSteps;
    const float q = (p.x() - left()) / cell();
    return q >= 0 && q < kSteps && std::fabs(p.x() - mid((int)q).x()) < 44 ? (int)q : -1;
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    const Theme& t = x.th;
    const int now = (int)fS.step;
    const float y = mid(0).y();
    c->drawRect(SkRect::MakeLTRB(mid(0).x(), y - 1, mid(kSteps - 1).x(), y + 1), fillP(t.line));
    c->drawRect(SkRect::MakeLTRB(mid(0).x(), y - 1, mid(now).x(), y + 1), fillP(t.accent));
    for (int i = 0; i < kSteps; ++i) {
      const SkPoint m = mid(i);
      const StepState s = fS.state((Step)i);
      const bool on = i == now, hot = i == fHot;
      const SkColor face = on ? t.accentFill : s == StepState::Todo ? t.panel : t.panel2;
      c->drawCircle(m, kDisc / 2 + 3, fillP(t.panel));  // the line keeps a small distance
      c->drawCircle(m, kDisc / 2, fillP(hot && !on ? mix(face, t.ink, 0.9f) : face));
      if (!on) { SkPaint p = lineP(s == StepState::Todo ? t.line : t.mut, 1); p.setAntiAlias(true); c->drawCircle(m, kDisc / 2 - 0.5f, p); }
      drawIcon(c, (Step)i, SkRect::MakeXYWH(m.x() - 9, m.y() - 9, 18, 18), on ? t.onAccent : s == StepState::Todo && !hot ? t.mut : t.ink);
      if (s == StepState::Done) {
        c->drawCircle(m.x() + 12, m.y() + 11, 6.5f, fillP(t.panel));
        c->drawCircle(m.x() + 12, m.y() + 11, 5.5f, fillP(t.ok));
        drawIcon(c, Pic::Tick, SkRect::MakeXYWH(m.x() + 8, m.y() + 7, 8, 8), inkOn(t.ok));
      } else if (s == StepState::Asks) {
        c->drawCircle(m.x() + 12, m.y() - 11, 5, fillP(t.panel));
        c->drawCircle(m.x() + 12, m.y() - 11, 3.5f, fillP(t.warn));
      }
      const std::string n = kNames[i], k = fS.count((Step)i);
      const float w = textW(x, n, 11), kw = k.empty() ? 0 : textW(x, k, 10) + 5, l = std::round(m.x() - (w + kw) / 2);
      textAt(c, x, n, l, kLineH - 7, 11, on ? t.ink : t.lab, false, on);
      if (!k.empty()) textAt(c, x, k, l + w + 5 + (on ? 1.f : 0.f), kLineH - 7, 10, t.mut);
    }
    const SkRect r = cutRect();
    const bool can = fS.sc.on && !fS.comparing();
    SkPaint p = lineP(fHot == kSteps && can ? t.mut : t.line, 1);
    p.setAntiAlias(true);
    c->drawRoundRect(r.makeInset(0.5f, 0.5f), 13, 13, p);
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
  if (fS.step == Step::Sounds) { const int i = sc.need(fS.picked); f += i < 0 ? "" : fS.picked + (sc.needs[(size_t)i].done ? "!" : "") + sc.needs[(size_t)i].name; }
  if (fS.step == Step::Level) f += one(sc.lufs);
  if (fS.step == Step::Export) f += fS.exporting() ? "x" : "";
  return f;
}
void Steps::refresh() {
  if (form() != fForm) animate();  // not now: the button that was pressed may be one of them
  else for (auto& f : fLive) f();
  fLine->invalidate();
  if (fList) fList->invalidate();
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

void Steps::build() {
  fForm = form();
  fLive.clear();
  fList = nullptr;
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
      fList = row->add<FitList>(fS);
      YGNodeStyleSetMinWidth(fList->node(), 300);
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

void FitList::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  const float W = bounds().width();
  c->drawRoundRect(bounds(), ctlCorner(6), ctlCorner(6), fillP(t.display));
  const Theme& d = t.screen ? *t.screen : t;
  if (fS.fits.empty()) {
    emptyLine(c, x, fS.sc.moments.empty() ? "Mark moments first" : "Press Find tempo", bounds(), bounds().height() / 2 + 4);
    return;
  }
  const song::Song* S = fS.app().arrangement()->song();
  const float dots0 = 176, dots1 = W - 118;
  for (size_t i = 0; i < fS.fits.size(); ++i) {
    const FitRow& r = fS.fits[i];
    const float y = kLine * (float)i, m = y + kLine / 2;
    const bool now = S && std::fabs(S->bpm - r.bpm) < 0.005 && !S->tempo.on();
    if (now) c->drawRect(SkRect::MakeXYWH(0, y, W, kLine), fillP(withAlpha(d.accent, 0.26f)));
    else if (i) c->drawRect(SkRect::MakeXYWH(8, y, W - 16, 1), fillP(withAlpha(d.line, 0.6f)));
    textAt(c, x, bpmText(r.bpm), 12, m + 4.5f, 13, d.ink, true, now);
    c->drawRect(SkRect::MakeXYWH(78, m - 3, 80, 6), fillP(withAlpha(d.ink, 0.12f)));
    c->drawRect(SkRect::MakeXYWH(78, m - 3, 80 * (float)r.fit, 6), fillP(r.land == r.musts ? d.ok : d.warn));
    if (dots1 > dots0 + 60) {
      c->drawRect(SkRect::MakeLTRB(dots0, std::round(m), dots1, std::round(m) + 1), fillP(withAlpha(d.ink, 0.22f)));
      for (size_t k = 0; k < r.off.size() && k < fS.fitHits.size(); ++k) {
        const int q = fS.fitHits[k];
        if (q < 0 || q >= (int)fS.sc.moments.size()) continue;
        const Moment& h = fS.sc.moments[(size_t)q];
        const float px = dots0 + 5 + (dots1 - dots0 - 10) * float(h.s / std::max(0.01, fS.sc.dur)), py = m - (float)std::clamp(r.off[k], -120.0, 120.0) / 120 * 8;
        const SkColor col = kindCol(d, h.kind);
        if (h.must) c->drawCircle(px, py, 4, fillP(col));
        else { SkPaint p = lineP(col, 1.3f); p.setAntiAlias(true); c->drawCircle(px, py, 3, p); }
      }
    }
    if (r.musts) {
      const std::string s = std::to_string(r.land) + " of " + std::to_string(r.musts) + (r.musts == 1 ? " lands" : " land");
      textAt(c, x, s, W - 12 - textW(x, s, 11), m + 4, 11, r.land == r.musts ? d.ok : d.lab);
    }
  }
}
bool FitList::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind != PointerEvent::Down || e.button) return false;
  const int i = (int)(p.y() / kLine);
  if (i >= 0 && i < (int)fS.fits.size()) fS.take(fS.fits[(size_t)i].bpm);
  return true;
}

}  // namespace fn::video
