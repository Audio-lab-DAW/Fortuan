// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: wishes and first steps, see grid_help.h.
#include "devices/grid_help.h"
#include "devices/grid_share.h"

#include <algorithm>
#include <cmath>

#include "frame/axolotl.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"

namespace fn::dev {
using namespace grid;
using fm::Value;

namespace grid {
const std::vector<Wish>& wishes() {
  static const std::vector<Wish> all = {
      {"wobble", "Make It Wobble", "Adds an LFO that moves a filter"},
      {"dirty", "Dirtier", "Adds a Drive module"},
      {"dark", "Darker", "Closes filter, or adds one"},
      {"wide", "Wider", "Adds Widen. Mono stays clean"},
      {"echo", "Echo", "Adds Echo Tape"},
      {"space", "More Space", "Adds a Hall reverb"},
      {"pump", "Pump on Beat", "Adds a Sidechain in time with the song"},
      {"skip", "Fewer Notes", "Adds a Chance module", true},
      {"jump", "Jump Octaves", "Sends some notes an octave up", true},
      {"stutter", "Stutter", "Adds a Note Repeat module", true},
  };
  return all;
}

const std::vector<FirstStep>& firstSteps() {
  static const std::vector<FirstStep> all = {{'h', "Play something to hear this device"},
                                             {'d', "Turn a dial"},
                                             {'f', "Right-click a dial, Put on Front"},
                                             {'m', "Add a module with +"},
                                             {'n', "Name it: Name Device, top left"},
                                             {'s', "Save it: Device\xE2\x80\xA6, top left"}};
  return all;
}

namespace {
// where a kind of step belongs before the Output: tone first, then width, echo, reverb, and what pumps last
int rank(const std::string& t) {
  if (t == "fx:side") return 4;
  if (t == "fx:hall" || t == "fx:reverb" || t == "verb") return 3;
  if (t == "fx:etape" || t == "fx:ech" || t == "delay") return 2;
  if (t == "fx:widen") return 1;
  return 0;
}
std::string idAt(const Patch& p, int i) { return p.mods[(size_t)i].id; }
const Knob& knobOf(const Patch& p, const std::string& id, const char* k) { return *kind(p.mods[(size_t)p.find(id)].type)->knob(k); }
double get(const Patch& p, const std::string& id, const char* k) { return p.mods[(size_t)p.find(id)].num(knobOf(p, id, k)); }
void put(Patch& p, const std::string& id, const char* k, double v) {
  const Knob& q = knobOf(p, id, k);
  p.set(p.find(id), k, Value::num(std::clamp(v, q.p.lo, q.p.hi)));
}
std::string stepOf(const Patch& p, const std::vector<std::string>& types) {  // the last step of one of these types
  std::string out;
  for (auto& s : readSteps(p).steps) if (std::find(types.begin(), types.end(), p.mods[(size_t)s.mod].type) != types.end()) out = idAt(p, s.mod);
  return out;
}
std::string addStep(Patch& p, const std::string& type) {
  const StepList l = readSteps(p);
  if (l.steps.empty()) return {};
  size_t at = l.steps.size() - 1;
  while (at > 1 && rank(p.mods[(size_t)l.steps[at - 1].mod].type) > rank(type)) --at;
  return stepBefore(p, idAt(p, l.steps[at].mod), type);
}
// a dial on the front under the wish's own name; false: the front is full
bool front(Patch& p, const std::string& id, const char* k, const char* name) {
  if (p.onFront(id, k)) return true;
  if (!p.toggleFront(id, k)) return false;
  auto items = p.frontItems();
  for (auto& f : items) if (f.m == id && f.k == k) f.n = name;
  p.setFront(items);
  return true;
}
// one module with one dial: added, or turned further when it is there
struct Plain { const char *id, *type, *k; double first, more; const char *dial, *says; };
const Plain kPlain[] = {
    {"dirty", "drive", "drive", 65, 15, "Dirt", "Drive added"},
    {"wide", "fx:widen", "width", 60, 20, "Width", "Widen added"},
    {"echo", "fx:etape", "blend", 30, 12, "Echo", "Echo Tape added"},
    {"space", "fx:hall", "mix", 35, 12, "Space", "Hall added"},
    {"pump", "fx:side", "depth", 75, 12, "Pump", "Sidechain added"},
    {"skip", "nchance", "amt", 60, -12, "Chance", "Chance added"},
    {"stutter", "nrepeat", "n", 4, 2, "Repeats", "Note Repeat added"},
};
}  // namespace

std::string grant(Patch& p, const std::string& id) {
  Patch q = p;
  auto done = [&](const std::string& m, const char* k, const char* name, std::string says) {
    if (!front(q, m, k, name)) says += ". Front is full";
    p = q;
    return says;
  };
  auto value = [&](const std::string& m, const char* k) { return knobOf(q, m, k).p.format(get(q, m, k)); };
  for (auto& w : kPlain) {
    if (id != w.id) continue;
    std::string m = stepOf(q, {w.type});
    if (!m.empty()) {
      const double was = get(q, m, w.k);
      put(q, m, w.k, w.more < 0 ? std::max(10., was + w.more) : was + w.more);
      const bool end = get(q, m, w.k) == was;
      return done(m, w.k, w.dial, std::string(w.dial) + (end ? " is at its end: " : ": ") + value(m, w.k));
    }
    m = addStep(q, w.type);
    if (m.empty()) return {};
    put(q, m, w.k, w.first);
    if (id == "stutter") put(q, m, "time", .125);
    return done(m, w.k, w.dial, w.says);
  }
  if (id == "wobble" || id == "dark") {
    const std::vector<std::string> filters = {"filt", "ladder", "morph"};
    std::string f = stepOf(q, filters);
    if (id == "dark") {
      if (f.empty()) {
        if (f = addStep(q, "filt"); f.empty()) return {};
        put(q, f, "cut", 2400);
        return done(f, "cut", "Cutoff", "Filter added");
      }
      put(q, f, "cut", std::max(120., get(q, f, "cut") / 2));
      return done(f, "cut", "Cutoff", "Cutoff: " + value(f, "cut"));
    }
    if (!f.empty())  // an LFO moves it already: further
      for (auto& c : q.cables) {
        const int a = q.find(c.a);
        if (c.b != f || a < 0 || q.mods[(size_t)a].type != "lfo") continue;
        put(q, f, "mod", get(q, f, "mod") + 15);
        return done(idAt(q, a), "rate", "Wobble", "LFO moves filter by " + value(f, "mod"));
      }
    if (f.empty() || !canMove(q, f)) f = addStep(q, "filt");  // an envelope may hold the filter that is there
    const std::string l = f.empty() ? std::string() : stepMover(q, f, "lfo");
    if (l.empty()) return {};
    put(q, f, "mod", std::max(65., get(q, f, "mod")));
    put(q, l, "rate", 2);
    return done(l, "rate", "Wobble", "LFO moves the filter. Wobble is its rate");
  }
  if (id == "jump") {
    for (auto& s : readSteps(q).steps) {  // Chance that sends its notes to a Transpose
      if (q.mods[(size_t)s.mod].type != "ntrans") continue;
      for (auto& c : q.cables) {
        const int a = q.find(c.a);
        if (c.b != idAt(q, s.mod) || c.bi != 0 || a < 0 || q.mods[(size_t)a].type != "nchance") continue;
        const std::string m = idAt(q, a);
        put(q, m, "amt", get(q, m, "amt") + 15);
        return done(m, "amt", "Jump", "Jump: " + value(m, "amt"));
      }
    }
    const std::string t = addStep(q, "ntrans"), c = t.empty() ? t : stepBefore(q, t, "nchance");
    if (c.empty()) return {};
    put(q, t, "semi", 12);
    put(q, c, "amt", 35);
    std::vector<Cable> on;
    for (auto& k : q.cables) if (k.a == t) on.push_back(k);
    for (auto& k : on) q.plug(c, 1, k.b, k.bi);  // the other notes go past it
    return done(c, "amt", "Jump", "Some notes go an octave up");
  }
  return {};
}
}  // namespace grid

namespace {
class Swimmer : public ui::View {  // the axolotl; it turns a little with every step
 public:
  explicit Swimmer(size_t step) : fTurn(-38 + 60.f * (float)step) { width(62).height(40).shrink(0); }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    frame::AxoLook l = frame::axoGold();
    l.fill = x.th.panel;
    l.lw = .5f;
    l.gw = .8f;
    l.sil = 1.1f;
    l.fine = 12;
    frame::drawAxolotl(c, {bounds().width() / 2, bounds().height() / 2 - 3}, 22, fTurn, l, 10, 8);
  }
  std::string describe() const override { return "axolotl"; }

 private:
  float fTurn;
};
}  // namespace

HelpBar::HelpBar(GridHost host) : fHost(std::move(host)) {
  row().padding(4, 10).gap(14).alignItems(1).shrink(0);
  fSteps = add<ui::View>();
  fSteps->row().gap(8).alignItems(1).shrink(0);
  ui::View* right = add<ui::View>();
  right->row().wrap().gap(5).alignItems(1).grow().shrink(1);
  for (auto& w : wishes()) {
    if (!w.fits(fHost.make)) continue;
    auto* b = right->add<ui::Button>(w.name);
    b->tip = w.tip;
    b->onClick = [this, id = std::string(w.id)] { wish(id); };
  }
  fText = right->add<ui::Label>("", 0, ui::Label::Mut);
  fText->lines(1);
  if (deviceMaker().learned) fDone = deviceMaker().learned();
  fMods = Patch::read(fHost.patch ? fHost.patch() : Value()).mods.size();
  look();
  build();
}

void HelpBar::say(const std::string& s) {
  if (s == fSays) return;
  fSays = s;
  fText->setText(s);
}

void HelpBar::keep() {
  if (deviceMaker().setLearned) deviceMaker().setLearned(fDone);
}

void HelpBar::did(char step) {
  if (fDone.find(step) != std::string::npos) return;
  fDone += step;
  keep();
  build();
}

void HelpBar::look() {
  const Patch p = Patch::read(fHost.patch ? fHost.patch() : Value());
  if (p.mods.size() > fMods) did('m');
  fMods = p.mods.size();
  if (!p.frontItems().empty()) did('f');
  if (!p.front.get("name").str().empty()) did('n');
}

void HelpBar::saw(const std::string& key) {
  if (key.rfind("gk:", 0) == 0) { did('d'); return; }
  say({});
  look();
}

void HelpBar::guide(bool on) {
  fDone.clear();
  if (!on) for (auto& s : firstSteps()) fDone += s.id;
  keep();
  look();
  build();
}

void HelpBar::wish(const std::string& id) {
  Patch p = Patch::read(fHost.patch ? fHost.patch() : Value());
  const std::string says = grant(p, id);
  if (!says.empty() && fHost.edit) fHost.edit(p.write(), "g");
  say(says.empty() ? "Connect something to Output first" : says);
  look();
  if (onEdited) onEdited();
}

void HelpBar::build() {
  fSteps->clearChildren();
  const auto& all = firstSteps();
  size_t n = 0;
  std::string next;
  for (auto& s : all) if (fDone.find(s.id) != std::string::npos) ++n; else if (next.empty()) next = s.text;
  fGuide = !next.empty();
  fSteps->setHidden(!fGuide);
  if (fGuide) {
    fSteps->add<Swimmer>(n);
    ui::View* text = fSteps->add<ui::View>();
    text->gap(1).width(236).shrink(0);
    text->add<ui::Label>("Step " + std::to_string(n + 1) + " of " + std::to_string(all.size()), 0, ui::Label::Mut);
    text->add<ui::Label>(next, 1, ui::Label::Ink)->lines(2);
  }
  relayout();
  invalidate();
}

void HelpBar::paint(SkCanvas* c, const ui::Ctx& x) {
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(x.th.panel);
  c->drawRRect(SkRRect::MakeRectXY(bounds(), 6, 6), p);
}

}  // namespace fn::dev
