// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: several sound cards at once (core/sound_cards.h), and their window.
#include "core/sound_cards.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "core/app_core.h"
#include "core/sound_page.h"
#include "core/ui/face_button.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "frame/settings.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"
#include "rest/rest_util.h"
#include "song/engine.h"

namespace fn {
using frame::Json;
namespace {
std::string file(AppCore& a) { return a.host().settingsDir() + "/sound-cards.json"; }
std::string num(double v, int places) { char t[40]; std::snprintf(t, sizeof t, "%.*f", places, v); return t; }
}  // namespace

SoundCards::SoundCards(AppCore& app) : fA(app) {
  std::string text;
  if (frame::readFile(file(app), &text)) {
    const Json j = Json::parse(text);
    if (const Json* L = j.find("cards"))
      for (const Json& q : L->a) if (const std::string u = q.get("uid"); !u.empty()) fKept.push_back({u, q.get("name"), q.find("on") && q.find("on")->boolean(), std::clamp(q.getNum("ms"), 0.0, 500.0)});
  }
  frame::CommandDef d;
  d.id = "audio.cards";
  d.title = "Several sound cards";
  d.group = "Sound";
  d.keywords = "multiple outputs interfaces speakers sync clock aggregate together delay line up";
  d.run = [this] { openCardsWindow(fA); };
  app.frame().cmds.add(std::move(d));
}

void SoundCards::save() const {
  Json L = Json::array();
  for (const Card& c : fKept) {
    Json q = Json::object();
    q.set("uid", c.uid).set("name", c.name).set("on", c.on).set("ms", c.ms);
    L.push(std::move(q));
  }
  Json j = Json::object();
  j.set("cards", std::move(L));
  frame::writeFileAtomic(file(fA), j.dump());
}

std::string SoundCards::leader() const { return fA.sound() ? fA.sound()->outputUid() : std::string(); }

SoundCards::Card& SoundCards::kept(const std::string& uid) {
  for (Card& c : fKept) if (c.uid == uid) return c;
  fKept.push_back({uid, "", false, 0});
  return fKept.back();
}

std::vector<SoundCards::Card> SoundCards::cards() const {
  std::vector<Card> v;
  const std::string first = leader();
  for (const std::string& o : frame::settingChoices()["audio.output"]) {
    const size_t bar = o.find('|');
    if (bar == std::string::npos || bar == 0) continue;  // "System default" is one of the others
    Card c{o.substr(0, bar), o.substr(bar + 1), false, 0};
    for (const Card& k : fKept) if (k.uid == c.uid) { c.on = k.on; c.ms = k.ms; }
    if (c.uid == first) { c.on = true; v.insert(v.begin(), std::move(c)); } else v.push_back(std::move(c));
  }
  for (const Card& k : fKept)  // one that is unplugged keeps its row while it is switched on
    if (k.on && std::none_of(v.begin(), v.end(), [&](const Card& c) { return c.uid == k.uid; })) v.push_back(k);
  return v;
}

const SoundCards::State* SoundCards::state(const std::string& uid) const {
  for (const State& s : fStates) if (s.uid == uid) return &s;
  return nullptr;
}

int SoundCards::along() const {
  const std::string first = leader();
  return (int)std::count_if(fKept.begin(), fKept.end(), [&](const Card& c) { return c.on && c.uid != first; });
}

void SoundCards::setOn(const std::string& uid, bool on) {
  if (fLining || uid == leader()) return;
  if (on && along() >= kMost) { fNote = "At most " + std::to_string(kMost + 1) + " cards at once"; if (onChanged) onChanged(); return; }
  fNote.clear();
  for (const Card& c : cards()) if (c.uid == uid) kept(uid).name = c.name;
  kept(uid).on = on;
  save();
  changed();
}

void SoundCards::setMs(const std::string& uid, double ms) {
  if (fLining) return;
  kept(uid).ms = std::clamp(ms, 0.0, 500.0);
  save();
  changed();
}

void SoundCards::lead(const std::string& uid) {
  const std::string was = leader();
  if (fLining || uid == was) return;
  if (!was.empty()) {  // the one that led plays on, beside the new one
    for (const Card& c : cards()) if (c.uid == was) kept(was).name = c.name;
    kept(was).on = true;
  }
  save();
  fA.frame().prefs.set("audio.output", Json(uid));  // its observer opens it; apply() follows with the new output
  changed();
}

void SoundCards::apply() {
  if (fLining) return;
  const std::string first = leader();
  std::string l, key;
  int n = 0;
  for (const Card& c : fKept) {
    if (!c.on || c.uid == first || n == kMost) continue;
    l += (n++ ? ",{\"uid\":" : "{\"uid\":") + Json(c.uid).dump() + ",\"ms\":" + num(c.ms, 2) + "}";
  }
  double ms = 0;
  for (const Card& c : fKept) if (c.uid == first) ms = c.ms;
  key = l + "|" + num(ms, 2);
  if (n) { key += "|" + first; for (const std::string& o : frame::settingChoices()["audio.output"]) key += "|" + o; }
  if (key == fKey || (!n && !fAny)) return;
  fKey = key;
  fAny = n > 0;
  fA.arrangement()->engine().send("{\"cmd\":\"cards\",\"ms\":" + num(n ? ms : 0, 2) + ",\"list\":" + Json("[" + l + "]").dump() + "}", [this](const std::string& a) { take(a); });
}

void SoundCards::ask() {
  if (fAny) fA.arrangement()->engine().send("{\"cmd\":\"cardstat\"}", [this](const std::string& a) { take(a); });
}

void SoundCards::take(const std::string& answer) {
  bool ok = false;
  const Json j = Json::parse(answer, &ok);
  if (!ok || !j.find("cards")) return;
  fStates.clear();
  fLater = j.getNum("later");
  for (const Json& q : j.find("cards")->a) fStates.push_back({q.get("uid"), q.get("state"), q.get("error"), q.getNum("ppm"), (int)q.getNum("gaps")});
  if (onChanged) onChanged();
}

void SoundCards::lineUp() {
  if (fLining) return;
  ui::ArrangeScreen& arr = *fA.arrangement();
  auto fail = [this](const std::string& s) { fLining = false; fNote = s; if (onChanged) onChanged(); };
  if (arr.playing()) { fail("Stop song first"); return; }
  if (arr.engine().microphone(true) < 0) { fail("This computer does not let Fortuan use the microphone"); return; }
  if (fA.sound() && fA.sound()->tone()) fA.sound()->toneOn(false);
  apply();
  fLined = {leader()};
  for (const Card& c : fKept) if (c.on && c.uid != fLined[0] && (int)fLined.size() <= kMost) fLined.push_back(c.uid);
  fNote.clear();
  fLining = true;
  fSeconds = 2.0 * (double)(fLined.size() + 1) + 0.6;
  const auto& p = fA.frame().prefs;
  const std::string in = p.text("audio.input");
  std::string l = "{\"cmd\":\"cardline\",\"db\":-20,\"ch\":" + std::to_string(std::max(0, std::atoi(p.text("audio.inputChannels").c_str()) - 1));
  if (!in.empty()) l += ",\"uid\":" + Json(in).dump();
  arr.engine().send(l + "}", [this, fail](const std::string& a) {
    bool ok = false;
    const Json j = Json::parse(a, &ok);
    if (ok && j.find("ok") && j.find("ok")->boolean()) return;
    fail("Not measured: " + (ok ? j.get("error", "the engine did not answer") : std::string("the engine did not answer")));
  });
  if (onChanged) onChanged();
}

void SoundCards::stopLineUp() {
  if (!fLining) return;
  fLining = false;
  fA.arrangement()->engine().send("{\"cmd\":\"cardlinestop\"}", nullptr);
  if (onChanged) onChanged();
}

void SoundCards::event(const Json& j) {
  if (!fLining) return;
  fLining = false;
  const Json* t = j.find("ms");
  if (j.find("ok") && j.find("ok")->boolean() && t && t->a.size() == fLined.size()) {
    for (size_t i = 0; i < fLined.size(); ++i) kept(fLined[i]).ms = std::clamp(t->a[i].num(), 0.0, 500.0);
    save();
    fNote = "Lined up";
  } else {
    const int k = (int)j.getNum("silent", -1);
    std::string who;
    if (k >= 0 && k < (int)fLined.size()) for (const Card& c : cards()) if (c.uid == fLined[(size_t)k]) who = c.name;
    fNote = who.empty() ? "Nothing heard. Check microphone" : "Microphone does not hear " + who;
  }
  fKey.clear();  // the new delays go in
  changed();
}

// ---------------------------------------------------------------------------------------------------------------- the window
namespace {
using ui::fillP;
using ui::textAt;
using ui::withAlpha;
constexpr float kW = 620;

// how a card follows: where its pace lies beside the leader's, and that it is in step
class StepView : public ui::View {
 public:
  StepView() { width(168).height(24); }
  std::string say;
  bool ok = false, needle = false;
  double ppm = 0;
  std::string hintAt(SkPoint) const override { return needle ? "Its clock is " + num(std::fabs(ppm), 0) + (ppm > 0 ? " millionths slower. Fortuan evens it out" : " millionths faster. Fortuan evens it out") : std::string(); }
  void set(const std::string& s, bool good, bool n, double p) {
    if (s == say && good == ok && n == needle && std::fabs(p - ppm) < 0.5) return;
    say = s; ok = good; needle = n; ppm = p;
    invalidate();
  }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const float y = bounds().centerY();
    float px = 0;
    if (needle) {
      c->drawRect(SkRect::MakeXYWH(0, std::round(y), 60, 1), fillP(x.th.lab));
      c->drawRect(SkRect::MakeXYWH(30, std::round(y) - 4, 1, 9), fillP(x.th.lab));
      c->drawCircle(30 + 27 * (float)std::clamp(ppm / 200, -1.0, 1.0), y + 0.5f, 4, fillP(ok ? x.th.ok : x.th.warn));
      px = 72;
    }
    textAt(c, x, say, px, y + 4, 12, ok ? x.th.ink : x.th.lab);
  }
};

class CardsSheet : public rest::Sheet {
 public:
  explicit CardsSheet(AppCore& a) : Sheet("Several sound cards", kW), fA(a), fC(a.cards()) {
    note->setHidden(true);
    fRows = body->add<ui::View>();
    fRows->gap(4);
    ui::View* f = body->add<ui::View>();
    f->row().alignItems(1).gap(10);
    fLine = f->add<ui::FaceButton>(ui::FaceButton::Main, "", "Line them up", [this] { fC.lineUp(); });
    fLine->tip = "A short sweep from each card in turn. The microphone hears which one is late";
    fStop = f->add<ui::FaceButton>(ui::FaceButton::Key, "stop", "Stop", [this] { fC.stopLineUp(); });
    fSay = f->add<ui::Label>("", 1, ui::Label::Mut);
    fSay->lines(2).grow().shrink(1);
    fC.onChanged = [this] { sync(); };
    sync();
    fC.ask();
  }
  ~CardsSheet() override { if (SoundCards* c = fA.cardsIf()) { c->onChanged = nullptr; c->stopLineUp(); } }
  void look() { fC.ask(); wakeAt(fA.ui().now() + 0.5); }
  void wake(double) override { fMayBuild = true; sync(); fMayBuild = false; look(); }
  void sync() {
    const std::vector<SoundCards::Card> L = fC.cards();
    std::string key;
    for (const auto& c : L) key += c.uid + "|";
    if (key != fKey) {
      if (!fList.empty() && !fMayBuild) { wakeAt(fA.ui().now()); return; }  // perhaps a click on one of the rows brought us here
      build(L, key);
    }
    const std::string first = fC.leader();
    const bool busy = fC.lining(), several = fC.along() > 0;
    for (size_t i = 0; i < L.size(); ++i) {
      const auto& c = L[i];
      Row& r = fList[i];
      const bool leads = c.uid == first;
      r.on->setOn(c.on);
      r.on->setEnabled(!leads && !busy);
      r.lead->setHidden(!c.on || leads);
      r.lead->setEnabled(!busy);
      r.ms->setHidden(!c.on || !several);
      r.ms->setEnabled(!busy);
      if (!r.ms->editing() && std::fabs(r.ms->value() - c.ms) > 0.004) r.ms->setValue(c.ms);
      const SoundCards::State* s = fC.state(c.uid);
      if (leads) r.step->set("Sets pace", true, false, 0);
      else if (!c.on) r.step->set("", false, false, 0);
      else if (!s) r.step->set("Not playing", false, false, 0);
      else if (s->state == "in step") r.step->set("In step", true, true, s->ppm);
      else r.step->set(s->state == "off" ? (s->error == "not connected" ? "Not connected" : "Does not open") : s->state == "finding" ? "Finding its place" : "Waiting", false, false, 0);
    }
    fLine->setHidden(busy);
    fLine->setEnabled(several);
    fStop->setHidden(!busy);
    char t[80];
    std::snprintf(t, sizeof t, "Everything sounds %.0f ms later, so that no card is late", fC.later());
    fSay->setText(busy ? "Quiet, please" : !fC.note().empty() ? fC.note() : several ? (fC.later() >= 1 ? t : "") : "Switch on a second card to play through both");
    body->relayout();
  }

 private:
  struct Row { ui::FaceButton *on = nullptr, *lead = nullptr; StepView* step = nullptr; ui::NumberField* ms = nullptr; };
  void build(const std::vector<SoundCards::Card>& L, const std::string& key) {
    fKey = key;
    fList.clear();
    fRows->clearChildren();
    for (const auto& c : L) {
      Row r;
      ui::View* v = fRows->add<ui::View>();
      v->row().alignItems(1).gap(10).height(28);
      const std::string uid = c.uid;
      r.on = v->add<ui::FaceButton>(ui::FaceButton::Tick, "", c.name, [this, uid] {
        for (const auto& k : fC.cards()) if (k.uid == uid) { fC.setOn(uid, !k.on); break; }
      });
      v->add<ui::View>()->grow();
      r.lead = v->add<ui::FaceButton>(ui::FaceButton::Key, "", "Let it lead", [this, uid] { fC.lead(uid); });
      r.lead->tip = "The others follow this card";
      r.step = v->add<StepView>();
      r.ms = v->add<ui::NumberField>(c.ms, 0, 500, "ms", 1);
      r.ms->width(84);
      r.ms->tip = "Plays this much later";
      r.ms->onChange = [this, uid](double x) { fC.setMs(uid, x); };
      fList.push_back(r);
    }
    fRows->relayout();
  }
  AppCore& fA;
  SoundCards& fC;
  ui::View* fRows = nullptr;
  std::vector<Row> fList;
  std::string fKey;
  bool fMayBuild = false;
  ui::FaceButton *fLine = nullptr, *fStop = nullptr;
  ui::Label* fSay = nullptr;
};
}  // namespace

void openCardsWindow(AppCore& app) {
  if (rest::Sheet* s = rest::findSheet("sound cards")) { s->close(); return; }
  if (app.sound()) app.sound()->findDevices(false, [&app] { if (rest::Sheet* s = rest::findSheet("sound cards")) static_cast<CardsSheet*>(s)->sync(); });
  auto* s = static_cast<CardsSheet*>(rest::openSheet(app, "sound cards", std::make_unique<CardsSheet>(app)));
  app.ui().placeLayer(s, {std::max(8.f, (app.ui().size().width() - kW) / 2), 96});
  s->look();
}

}  // namespace fn
