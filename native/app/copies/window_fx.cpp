// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the window that makes a copy of an effect (Ilja's pick EF2, 28 Dec 2026, and Ilja's own words: a trained copy, but
// also versions of the track, "basically exact"): which kind, which dials go on turning, in how many steps, and how large it gets.
#include <cmath>

#include "arrange/arrange.h"
#include "copies/copies.h"
#include "copies/dots.h"
#include "core/app_core.h"
#include "core/ui/face_button.h"
#include "devices/plug_face.h"
#include "devices/song_link.h"
#include "rest/rest_util.h"
#include "song/song.h"

namespace fn::copies {
using rest::Sheet;
using ui::Label;
using ui::View;

namespace {
constexpr const char* kId = "keep-effect";

class FxSheet : public Sheet {
 public:
  FxSheet(AppCore& app, int ti, const std::string& fx) : Sheet("Freeze effect and keep dials", 500), fA(app) {
    song::Song& S = *rest::songOf(app);
    fAll = fxDialsOf(S, ti, fx);
    fP = fxPlanFor(S, ti, fx);
    fTakes = canTakeFx(S, ti, fx, &fWhy);
    body->gap(8);
    View* k = body->add<View>();
    k->row().alignItems(1).gap(6);
    fLearn = k->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Learned copy", [this] { kind(false); });
    fLearn->tip = "Works on new sounds too. Good for drives, amps, EQs and reverbs";
    fTake = k->add<ui::FaceButton>(ui::FaceButton::Choice, "", "Versions of track", [this] { kind(true); });
    fTake->tip = fTakes ? "Exact, also for effects that move. Only for what track plays now" : fWhy;
    fTell = body->add<Label>("", 2, Label::Mut);
    fRows = body->add<View>();
    fRows->gap(4);
    View* act = body->add<View>();
    act->row().alignItems(1).gap(8);
    fSay = act->add<Label>("", 1, Label::Mut);
    fSay->oneLine().grow().shrink(1);
    fSize = act->add<Label>("", 2, Label::Ink, 600);
    fSize->oneLine();
    fGo = act->add<ui::FaceButton>(ui::FaceButton::Main, "", "Make copy", [this] { go(); });
    show();
  }
  ~FxSheet() override { *fAlive = false; }
  std::string describe() const override { return "Keep effect window"; }
  void wake(double t) override {
    Sheet::wake(t);
    if (!fWork) return;
    fSay->setText(std::to_string((int)std::lround(progress(*fWork) * 100)) + "%");
    wakeAt(t + .5);
  }

 private:
  void kind(bool takes) {
    fP.takes = takes;
    fP.anyway = false;
    note->setText("");
    show();
  }
  void show() {
    fLearn->setOn(!fP.takes);
    fTake->setOn(fP.takes);
    fLearn->setEnabled(!fWork);
    fTake->setEnabled(!fWork && fTakes);
    fTell->setText(fP.takes ? "Track is recorded through " + fP.name + " at each step and frozen. Its dials move between recordings."
                            : "Fortuan plays test sounds through " + fP.name + " and learns how it answers. Then it plays without it.");
    fRows->clearChildren();
    for (size_t i = 0; i < fP.dials.size(); ++i) {
      View* r = fRows->add<View>();
      r->row().alignItems(1).gap(8);
      auto* b = r->add<ui::FaceButton>(ui::FaceButton::Drop, "", fP.dials[i].d.label, [this, i] { pick(i); });
      b->width(170);
      b->tip = "Another dial";
      b->setEnabled(!fWork);
      r->add<Dots>(fP.dials[i], [this, i](int n) { fP.dials[i].steps = n; size(); })->setEnabled(!fWork);
      r->add<View>()->grow();
      r->add<ui::Button>("Remove", [this, i] { fP.dials.erase(fP.dials.begin() + (long)i); show(); })->setEnabled(!fWork && (!fP.takes || fP.dials.size() > 1));
    }
    fMore = nullptr;
    if (fP.dials.size() < kStartDials && fAll.size() > fP.dials.size()) {
      auto* b = fRows->add<ui::Button>("Add dial…", [this] { pick(fP.dials.size()); });
      b->tip = "Up to four";
      b->setEnabled(!fWork);
      fMore = b;
    }
    fGo->setText(fWork ? "Stop" : fP.anyway ? "Make it anyway" : "Make copy");
    fGo->setEnabled(fWork || !fP.takes || !fP.dials.empty());
    size();
    relayout();
  }
  void size() {
    const Size s = sizeOf(fP);
    fSize->setText((fP.takes ? "About " : "At most ") + sizeText(s.bytes));
    if (!fWork) fSay->setText(std::to_string(s.runs) + (s.runs == 1 ? " recording" : " recordings"));
  }
  void pick(size_t i) {
    std::vector<ui::MenuItem> m;
    for (const Dial& d : fAll) {
      const bool mine = i < fP.dials.size() && fP.dials[i].d.k == d.d.k;
      if (!mine && std::any_of(fP.dials.begin(), fP.dials.end(), [&](const Dial& o) { return o.d.k == d.d.k; })) continue;
      ui::MenuItem it;
      it.label = d.d.label;
      it.check = i < fP.dials.size();
      it.checked = mine;
      it.run = [this, alive = fAlive, i, d] {
        if (!*alive) return;
        if (i < fP.dials.size()) fP.dials[i] = d; else fP.dials.push_back(d);
        show();
      };
      m.push_back(std::move(it));
      if (m.size() >= 200) break;
    }
    const SkRect r = (i < fP.dials.size() ? fRows->children()[i].get() : (View*)fMore)->winRect();
    if (window()) ui::openMenu(*window(), std::move(m), {r.left(), r.bottom() + 2});
  }
  void go() {
    if (fWork) { stop(fA, fWork); return; }
    song::Song* S = rest::songOf(fA);
    const int ti = S ? S->trackIndex(fP.track) : -1;
    if (ti < 0 || S->fxAt(ti, fP.fx) < 0) { close(); return; }
    // as it stands now, with the dials that were picked here
    const FxPlan now = fxPlanFor(*S, ti, fP.fx);
    fP.value = now.value;
    fP.secs = now.secs;
    for (const Dial& d : fxDialsOf(*S, ti, fP.fx)) for (Dial& o : fP.dials) if (o.d.k == d.d.k) o.d.def = d.d.def;
    note->setText("");
    AppCore* ap = &fA;
    auto w = make(fA, fP, [this, ap, alive = fAlive, name = fP.name, takes = fP.takes](std::string why) {
      if (why.empty()) {
        const double off = *alive && fWork ? -offOf(*fWork) : 0;
        char t[96] = "";
        if (off > 0) std::snprintf(t, sizeof t, ". What differs lies %d dB under the sound", (int)std::lround(off));
        ap->ui().notify(takes ? "Track is frozen, dials of " + name + " still turn. Unfreeze brings the real one back" : "A copy plays for " + name + t, 1);
      }
      if (!*alive) { if (!why.empty() && why != "stopped" && why.rfind("rough", 0) != 0) ap->ui().notify("Copy did not work: " + why, 3); return; }
      if (why.empty()) { close(); return; }
      fWork = nullptr;
      if (why.rfind("rough", 0) == 0) {
        fP.anyway = true;
        note->setText(name + " moves or answers slowly, so a learned copy is only roughly like it" + (fTakes ? ". Versions of track are exact" : ""));
      } else note->setText(why == "stopped" ? "Stopped. Nothing was changed" : "Did not work: " + why + ". Nothing was changed");
      show();
    });
    if (!*fAlive || !busy()) return;
    fWork = w;
    show();
    wakeAt(now_() + .3);
  }
  double now_() const { return View::now(); }

  AppCore& fA;
  FxPlan fP;
  std::vector<Dial> fAll;
  bool fTakes = false;
  std::string fWhy;
  std::shared_ptr<FxWork> fWork;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  View *fRows, *fMore = nullptr;
  ui::FaceButton *fLearn, *fTake, *fGo;
  Label *fTell, *fSay, *fSize;
};
}  // namespace

void openFx(AppCore& app, int ti, const std::string& fx) {
  song::Song* S = rest::songOf(app);
  if (!S) { rest::needSong(app); return; }
  std::string why;
  if (!canCopyFx(*S, ti, fx, &why)) { app.ui().notify(why, 0); return; }
  const fm::Value p = dev::songPlug(S->trackValue(ti).get("fx").at((size_t)S->fxAt(ti, fx)));
  if (p.isObj() && fxDialsOf(*S, ti, fx).empty()) {
    if (dev::plugWanted) dev::plugWanted(std::string(p.get("key").str()));
    app.ui().notify("Plug-in is still being read. Try again in a moment", 0);
    return;
  }
  rest::openSheet(app, kId, std::make_unique<FxSheet>(app, ti, fx));
}

std::vector<ui::MenuItem> fxRows(AppCore& app, int ti, const std::string& fx) {
  std::vector<ui::MenuItem> v;
  song::Song* S = rest::songOf(app);
  if (!S || ti < 0 || ti >= (int)S->tracks.size()) return v;
  AppCore* ap = &app;
  const std::string id = S->tracks[(size_t)ti].id;
  if (S->isFxCopy(ti, fx) && !S->tracks[(size_t)ti].frozen) {
    ui::MenuItem m{"Real Effect Back", [ap, id, fx] { if (song::Song* s = rest::songOf(*ap)) realFxBack(*ap, s->trackIndex(id), fx); }};
    m.sub = "With dials as they stand on copy";
    v.push_back(std::move(m));
  } else if (canCopyFx(*S, ti, fx)) {
    ui::MenuItem m{"Freeze and Keep Dials…", [ap, id, fx] { if (song::Song* s = rest::songOf(*ap)) openFx(*ap, s->trackIndex(id), fx); }};
    m.sub = "A copy that plays without it";
    v.push_back(std::move(m));
  }
  return v;
}

}  // namespace fn::copies
