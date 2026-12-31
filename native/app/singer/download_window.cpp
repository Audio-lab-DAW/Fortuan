// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the window of a singing network the user may download (singer_files.h): what it does, what it weighs
// and who made it, then Download or Not now. It can be closed while it downloads. A still picture; no frames of its own,
// only while a download runs it looks five times a second (wakeAt, the window's frame clock).
#include <algorithm>
#include <cmath>

#include "ai/ai.h"
#include "core/ui/label_text.h"
#include "core/ui/widgets.h"
#include "core/ui/win_tab.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "singer/singer_files.h"

namespace fn::singer {
namespace {

using ui::Box;
using ui::Button;
using ui::Label;
using ui::View;

SkPaint stroke(SkColor col, float w) {
  SkPaint p;
  p.setAntiAlias(true);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(w);
  p.setStrokeCap(SkPaint::kRound_Cap);
  p.setStrokeJoin(SkPaint::kRound_Join);
  p.setColor(col);
  return p;
}

// a plain machine wave on the left, an arrow, a voice with swells and breaths on the right
class Turns : public View {
 public:
  Turns() { height(96); }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const SkRect r = bounds();
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.well);
    c->drawRRect(SkRRect::MakeRectXY(r, ui::cardCorner(8), ui::cardCorner(8)), p);
    const float mid = 40, half = (r.width() - 36) / 2, left = 16, right = r.width() - 16;
    const float l1 = left + half - 14, r0 = right - half + 14;

    SkPathBuilder sketch;  // every swing the same: square steps
    const int swings = 7;
    const float step = (l1 - left) / swings;
    sketch.moveTo(left, mid);
    for (int i = 0; i < swings; ++i) {
      const float x0 = left + i * step, up = i % 2 ? mid + 12 : mid - 12;
      sketch.lineTo(x0, up);
      sketch.lineTo(x0 + step, up);
    }
    sketch.lineTo(l1, mid);
    c->drawPath(sketch.detach(), stroke(x.th.mut, 1.5f));

    const float ax = r.width() / 2;
    SkPathBuilder arrow;
    arrow.moveTo(ax - 8, mid);
    arrow.lineTo(ax + 8, mid);
    arrow.moveTo(ax + 3, mid - 5);
    arrow.lineTo(ax + 8, mid);
    arrow.lineTo(ax + 3, mid + 5);
    c->drawPath(arrow.detach(), stroke(x.th.lab, 1.5f));

    const int bars = std::max(8, (int)((right - r0) / 4));
    const float pitch = (right - r0) / (bars - 1);
    const SkPaint voice = stroke(x.th.accent, 2);
    for (int i = 0; i < bars; ++i) {
      const float u = (float)i / (bars - 1);
      // two words with a breath between them, each swelling and fading, its edge never twice the same
      const float word = u < .42f ? std::sin(3.14159f * u / .42f) * .8f : u < .50f ? 0.f : std::sin(3.14159f * (u - .50f) / .50f);
      const float grain = .72f + .28f * std::fabs(std::sin(i * 1.9f) * std::cos(i * .7f + .4f));
      const float h = 1 + 23 * std::pow(std::max(0.f, word), .7f) * grain;
      c->drawLine(r0 + i * pitch, mid - h, r0 + i * pitch, mid + h, voice);
    }

    auto caption = [&](const std::string& s, float centre, SkColor col) {
      const float w = utf8::width(ui::labelFont(x.text, s, 10.5f), s);
      ui::labelAt(c, x, s, centre - w / 2, r.height() - 10, 10.5f, col);
    };
    caption("Lyrics", (left + l1) / 2, x.th.mut);
    caption("Real voice", (r0 + right) / 2, x.th.lab);
  }
  std::string describe() const override { return "lyrics to real voice"; }
};

class Bar : public View {
 public:
  Bar() { height(6); }
  void set(double f) { if (std::fabs(f - fF) > .002) { fF = std::clamp(f, 0.0, 1.0); invalidate(); } }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.well);
    c->drawRRect(SkRRect::MakeRectXY(bounds(), ui::ctlCorner(3), ui::ctlCorner(3)), p);
    p.setColor(x.th.accent);
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeWH(bounds().width() * (float)fF, bounds().height()), ui::ctlCorner(3), ui::ctlCorner(3)), p);
  }

 private:
  double fF = 0;
};

// the sign in front of "Ready": a mark, not a box one could untick
class Tick : public View {
 public:
  Tick() { width(14).height(14); }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPathBuilder b;
    b.moveTo(2, 7.5f);
    b.lineTo(5.5f, 11);
    b.lineTo(12, 3.5f);
    c->drawPath(b.detach(), stroke(x.th.ok, 2));
  }
};

class DownloadView : public Box {
 public:
  DownloadView(ai::AiServices& ai, const NetFile& n) : Box(Box::Panel2, 8, true), fAi(ai), fId(n.id), fMb(n.file.mb) {
    width(360).padding(12).gap(10);
    outset = 14;
    View* head = add<View>();
    head->row().alignItems(1).gap(8);
    head->add<View>()->grow();
    ui::addWinTab(this, head, n.name);
    add<Turns>();
    View* words = add<View>();
    words->gap(4).padding(0, 2);
    fWhat = words->add<Label>(n.what, 3, Label::Ink, 600);
    fSay = words->add<Label>("", 2, Label::Lab);
    Label* facts = words->add<Label>(std::to_string(std::lround(n.file.mb)) + " MB · " + n.licence + " · " + n.by, 1, Label::Mut);
    facts->tip = n.link;

    fStatus = add<View>();
    fStatus->gap(6).padding(0, 2);
    View* line = fStatus->add<View>();
    line->row().alignItems(1).gap(6);
    fTick = line->add<Tick>();
    fText = line->add<Label>("", 2, Label::Custom);
    fText->grow().shrink(1);
    fText->colorFn = [this](const ui::Theme& t) { return fPhase == Stage::Failed ? t.warn : t.lab; };
    fBar = fStatus->add<Bar>();

    fButtons = add<View>();
    fButtons->row().gap(8).alignItems(1);
    refresh();
  }
  // what the state is now; the buttons are made anew only when it is another kind of state
  void refresh() {
    const State st = state(fAi, fId);
    const bool first = !fMade, turned = first || st.phase != fPhase;
    fPhase = st.phase;
    fMade = true;
    const bool busy = st.phase == Stage::Loading || st.phase == Stage::Checking;
    std::string text;
    if (st.phase == Stage::Loading)
      text = st.megabytes > 0 ? std::to_string((long long)st.megabytes) + " of " + std::to_string(std::lround(fMb)) + " MB" : "Connecting…";
    else if (st.phase == Stage::Checking) text = "Checking file…";
    else if (st.phase == Stage::Ready) text = "Ready";
    else if (st.phase == Stage::Failed) text = st.error;
    if (busy) fBar->set(st.fraction);
    fText->setText(text);
    if (turned) {
      fWhat->setText(st.phase == Stage::Ready ? "Vocal now sings with a real voice." : netFile(fId)->what);
      fSay->setText(busy ? "You can close this window." : st.phase == Stage::Ready ? "Everything stays on this computer." : "Optional. Everything stays on this computer.");
      fWhat->refresh();
      fSay->refresh();
      fText->refresh();
      fStatus->setHidden(text.empty());
      fTick->setHidden(st.phase != Stage::Ready);
      fBar->setHidden(!busy);
      fButtons->clearChildren();
      if (st.phase != Stage::Ready) fButtons->add<View>()->grow();
      if (busy) {
        button("Stop", [this] { stop(fId); refresh(); });
      } else if (st.phase == Stage::Ready) {
        button("Remove", [this] { askRemove(); });
        fButtons->add<View>()->grow();
        button("Done", [this] { window()->closeLayer(this); })->setOn(true);
      } else {
        button("Not now", [this] { window()->closeLayer(this); });
        button(st.phase == Stage::Failed ? "Try again" : "Download", [this] { begin(); })->setOn(true);
      }
      relayout();
    }
    if (busy && window() && !fWaiting) {
      fWaiting = true;
      wakeAt(now() + 0.2);
    }
  }
  void wake(double) override {
    fWaiting = false;
    refresh();
  }
  void begin() {
    start(fAi, fId);
    refresh();
  }
  void askRemove() {
    ui::Window& w = *window();
    const NetFile* n = netFile(fId);
    std::weak_ptr<int> life = fLife;
    ui::openAsk(w, winRect(), "Remove " + (n ? n->name : fId) + "?", "Lines sung already stay. New ones stay silent.", {"Keep", "Remove"},
                [this, life, &w](int i) {
                  if (i != 1 || life.expired() || !w.hasLayer(this)) return;
                  const bool gone = remove(fAi, fId);
                  refresh();
                  if (!gone) w.notify("Could not remove file.", 3);
                });
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(ui::winBody(x.th.panel2));
    c->drawRRect(SkRRect::MakeRectXY(bounds(), ui::winCorner(8), ui::winCorner(8)), p);
    if (x.th.flat) c->drawRRect(SkRRect::MakeRectXY(bounds().makeInset(0.5f, 0.5f), x.th.radiusW, x.th.radiusW), stroke(x.th.tipEdge, 1));
  }
  bool key(const KeyEvent& e) override {
    if (e.key == fn::Key::Escape) { window()->closeLayer(this); return true; }
    return false;
  }
  std::string describe() const override { return "download " + fId; }

 private:
  Button* button(const std::string& text, std::function<void()> f) {
    Button* b = fButtons->add<Button>(text, std::move(f));
    b->minWidth(84);
    return b;
  }
  ai::AiServices& fAi;
  const std::string fId;
  const double fMb;
  Stage fPhase = Stage::Idle;
  bool fMade = false, fWaiting = false;
  View *fStatus, *fButtons;
  Tick* fTick;
  Label *fText, *fWhat, *fSay;
  Bar* fBar;
  std::shared_ptr<int> fLife = std::make_shared<int>(0);
};

}  // namespace

ui::View* openDownload(ai::AiServices& ai, const std::string& id) {
  const NetFile* n = netFile(id);
  if (!n) return nullptr;
  ui::Window& w = ai.win;
  if (!available(ai)) { w.notify(n->name + ": not available in this version", 2); return nullptr; }
  for (ui::View* l : w.layers())
    if (l->describe() == "download " + id) {
      static_cast<DownloadView*>(l)->refresh();
      w.raise(l);
      return l;
    }
  const SkSize s = w.size();
  auto v = std::make_unique<DownloadView>(ai, *n);
  DownloadView* d = v.get();
  w.openLayer(std::move(v), {std::max(0.f, (s.width() - 360) / 2), std::max(0.f, s.height() * 0.18f)}, false, false);
  d->refresh();  // attached now: a running download is watched again
  return d;
}

}  // namespace fn::singer
