// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Start my mix, the window and its song edits (startmix.h).
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "ai/studio.h"
#include "arrange/arrange.h"
#include "devices/catalog.h"
#include "devices/song_link.h"
#include "frame/frame.h"
#include "rest/mixcheck.h"
#include "rest/mixstore.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "rest/startmix.h"

namespace fn::rest {

using fm::Value;

namespace {
constexpr float kW = 560, kPageH = 360;

std::vector<StartTrack> aboutTracks(song::Song& S) {
  std::vector<StartTrack> out;
  for (size_t i = 0; i < S.tracks.size(); ++i) {
    StartTrack a;
    a.role = fn::ai::roleOf(S.trackValue((int)i));
    for (auto& f : S.tracks[i].fx) a.compressed = a.compressed || f.type == "comp" || f.type == "glue" || f.type == "ott" || f.type == "mband" || f.type == "dbus";
    out.push_back(std::move(a));
  }
  return out;
}

std::vector<Proposal> proposalsNow(AppCore& app) {
  song::Song* S = songOf(app);
  auto s = MixStore::of(app).latest();
  if (!S || !s) return {};
  return startProposals(*s, trackInfos(app), aboutTracks(*S), mixFindings(app));
}

class StartSheet : public Sheet {
 public:
  explicit StartSheet(AppCore& app) : Sheet("Start my mix", kW), fApp(app) {
    fPage = body->add<View>();
    fPage->height(kPageH).gap(6);
    View* foot = body->add<View>();
    foot->row().gap(8).alignItems(1);
    fGo = foot->add<ui::Button>("Apply", [this] { go(); });
    fUndo = foot->add<ui::Button>("Undo", [this] { undo(); });
    fUndo->tip = "Takes all of it back";
    MixStore& st = MixStore::of(app);
    st.listen(this, [this] { wakeAt(now()); }, false);
    if (!st.fresh()) st.want();
  }
  ~StartSheet() override { if (fApp.ui().root()) MixStore::of(fApp).forget(this); }
  void show() { MixStore::of(fApp).look(); fill(); }
  void wake(double) override { fill(); }

 private:
  void say(const std::string& t) { note->setText(t); }
  void go() {
    const int n = applyProposals(fApp, fList);
    if (!n) return;
    fDone = n;
    song::Song* S = songOf(fApp);
    fSeq = S ? S->history().seq() : 0;
    fill();
  }
  void undo() {
    song::Song* S = songOf(fApp);
    if (!S || !fDone || S->history().seq() != fSeq) return;
    S->undo();
    fApp.arrangement()->edited(true);
    fDone = 0;
    fList.clear();
    fMade = nullptr;
    MixStore::of(fApp).want();
    fill();
  }
  void count() {
    const size_t n = (size_t)std::count_if(fList.begin(), fList.end(), [](const Proposal& p) { return p.on; });
    fGo->setText("Apply " + std::to_string(n) + (n == 1 ? " change" : " changes"));
    fGo->setHidden(fDone || !n);
  }
  void fill() {
    MixStore& st = MixStore::of(fApp);
    auto s = st.latest();
    fPage->clearChildren();
    song::Song* S = songOf(fApp);
    fUndo->setHidden(!fDone || !S || S->history().seq() != fSeq);
    if (fDone) {
      wait(std::to_string(fDone) + (fDone == 1 ? " change is" : " changes are") + " in your song. Play it and compare.");
      say("One undo step.");
    } else if (!S) wait("Open a song first.");
    else if (!s || !st.fresh()) {
      wait("Listening to every track once. This runs quietly and stops when you press Play.");
      say(st.status());
      if (!st.wanted()) st.want();
    } else {
      if (s != fMade) { fList = proposalsNow(fApp); fMade = s; }
      auto* sc = fPage->add<ui::ScrollView>();
      sc->grow().shrink(1);
      View* list = sc->content();
      list->gap(6);
      for (size_t i = 0; i < fList.size(); ++i) row(list, i);
      if (fList.empty()) wait("Nothing to propose: levels, EQ and dynamics look fine.");
      say("Measured over " + s->what + ". Nothing changes until you press Apply.");
    }
    count();
    fPage->relayout();
    invalidate();
  }
  void row(View* list, size_t i) {
    const Proposal& p = fList[i];
    auto* box = list->add<ui::Box>(ui::Box::Panel, 6, true);
    box->row().alignItems(1).gap(10).padding(8, 10);
    static const char* const kKind[] = {"Level", "EQ", "EQ", "Dynamics"};
    ui::Button* tick = box->add<ui::Button>(p.on ? "\xE2\x9C\x93" : " ", nullptr);
    tick->width(30);
    tick->setOn(p.on);
    tick->tip = "Take this one along";
    tick->onClick = [this, i, tick] {
      fList[i].on = !fList[i].on;
      tick->setOn(fList[i].on);
      tick->setText(fList[i].on ? "\xE2\x9C\x93" : " ");
      count();
      invalidate();
    };
    View* l = box->add<View>();
    l->gap(2).grow().shrink(1);
    l->add<ui::Label>(p.title, 2, ui::Label::Ink, 600)->lines(2);
    l->add<ui::Label>(p.why, 1, ui::Label::Lab)->lines(2);
    box->add<ui::Label>(kKind[p.what], 1, ui::Label::Accent);
  }
  void wait(const std::string& t) { fPage->add<ui::Label>(t, 2, ui::Label::Mut)->lines(3); }

  AppCore& fApp;
  View* fPage = nullptr;
  ui::Button *fGo = nullptr, *fUndo = nullptr;
  std::vector<Proposal> fList;
  MixStore::Snap fMade;
  int fDone = 0;
  uint64_t fSeq = 0;
};
}  // namespace

int applyProposals(AppCore& app, const std::vector<Proposal>& list) {
  song::Song* S = songOf(app);
  if (!S) return 0;
  const size_t before = S->history().undoSteps().size();
  const auto& cat = dev::Catalog::get();
  int n = 0, at = 0;
  std::map<int, std::vector<dev::Band>> eq;  // a track gets one Pro EQ with all its bands
  std::map<int, const Proposal*> comp;
  for (auto& p : list) {
    const int t = p.on ? S->trackIndex(p.track) : -1;
    if (t < 0) continue;
    if (p.what == Proposal::Level) { S->setTrackNum(t, "vol", std::min(1.25, S->tracks[t].vol * std::pow(10, p.amount / 20))); ++n; }
    else if (p.what == Proposal::Comp) comp[t] = &p;
    else {
      dev::Band b;
      if (p.what == Proposal::LowCut) { b.t = "highpass"; b.f = p.hz; b.q = .7; }
      else { b.t = "peaking"; b.f = p.hz; b.q = 1.4; b.g = -p.amount; }
      eq[t].push_back(b);
    }
  }
  std::map<int, bool> touched;
  for (auto& [t, b] : eq) touched[t] = true;
  for (auto& [t, c] : comp) touched[t] = true;
  for (auto& [t, unused] : touched) {
    const Value F = S->trackValue(t).get("fx");
    std::vector<Value> xs;
    for (size_t i = 0; i < F.size(); ++i) xs.push_back(F.at(i));
    const std::string id = "sm" + std::to_string(S->history().seq()) + "-" + std::to_string(t) + "-" + std::to_string(at++);
    if (auto it = eq.find(t); it != eq.end()) {
      if (const dev::DeviceDef* d = cat.fx("eq")) {
        dev::DeviceState st = dev::DeviceState::fresh(*d, id + "e");
        st.bands = it->second;
        xs.push_back(dev::fxValue(Value(), st));
        n += (int)it->second.size();
      }
    }
    if (auto it = comp.find(t); it != comp.end()) {
      if (const dev::DeviceDef* d = cat.fx("comp")) {
        const Proposal& p = *it->second;
        dev::DeviceState st = dev::DeviceState::fresh(*d, id + "c");
        st.v["threshold"] = p.amount; st.v["ratio"] = p.ratio; st.v["attack"] = p.attack; st.v["release"] = p.release;
        st.v["knee"] = 6; st.v["makeup"] = 0;
        st.s["style"] = p.style;
        xs.push_back(dev::fxValue(Value(), st));
        ++n;
      }
    }
    S->setTrackDevices(t, "fx", fm::makeArr(std::move(xs)), false);
  }
  if (S->history().undoSteps().size() <= before) return 0;
  S->squashSince(before, "Start my mix");
  app.arrangement()->edited(true);
  MixStore::of(app).want();
  return n;
}

void openStartMix(AppCore& app) {
  if (!songOf(app)) return needSong(app);
  auto* s = static_cast<StartSheet*>(findSheet("mix.start"));
  if (!s) s = static_cast<StartSheet*>(openSheet(app, "mix.start", std::make_unique<StartSheet>(app)));
  s->show();
}

}  // namespace fn::rest
