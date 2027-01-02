// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the list of what is connected (see connected.h).
#include "ctl/connected.h"

#include <algorithm>
#include <cctype>

#include <yoga/Yoga.h>

#include "core/app_core.h"
#include "core/ui/soon.h"
#include "ctl/controllers.h"
#include "ctl/grid.h"
#include "ctl/playable.h"
#include "frame/frame.h"
#include "frame/store.h"
#include "keyboard/key_piano.h"
#include "mice/mice.h"

namespace fn::ctl {

using ui::Button;
using ui::Label;
using ui::MenuItem;
using ui::View;

namespace {
bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
std::string lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
// the green lamp of a device that works; grey when it is off or cannot; bright for a moment when it sends something
class Lamp : public View {
 public:
  explicit Lamp(bool live) : fLive(live) { width(10).height(10); }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(flash ? x.th.accent : fLive ? x.th.ok : x.th.dis);
    c->drawCircle(bounds().width() / 2, bounds().height() / 2, flash ? 5 : 3.5f, p);
  }
  bool hitSelf(SkPoint) const override { return false; }
  bool flash = false;

 private:
  bool fLive;
};
// which number a slot is of its kind: "Knob 3" -> 2
int numberOf(const std::string& t) { const size_t c = t.find(':'); return c == std::string::npos ? -1 : std::atoi(t.c_str() + c + 1); }
constexpr const char* kPadCommands[] = {"play", "stop", "rec", "loop", "click", "undo", "devPrev", "devNext",
                                        "trkPrev", "trkNext", "tbPrev", "tbNext", "bankPrev", "bankNext", "redo", "play"};
}  // namespace

// ============================================================================================ ready layouts
// Researched ways people set up eight knobs and some pads: on the instrument, on the mixer, on the transport.
std::vector<Ready> keyboardLayouts(const Template& t) {
  bool knobs = false, pads = false;
  for (auto& s : t.slots) {
    if (s.num < 0) continue;
    knobs |= starts(s.target, "@dev:");
    pads |= starts(s.target, "@pad:");
  }
  std::vector<Ready> v;
  if (!knobs && !pads) return v;
  v.push_back({"play", "Instrument", "Knobs: selected device. Pads: drum kit."});
  if (knobs) v.push_back({"levels", "Mixer levels", "Knobs: levels of 8 tracks."});
  if (knobs) v.push_back({"pan", "Mixer pans", "Knobs: pans of 8 tracks."});
  if (pads) v.push_back({"live", "Live control", "Pads: play, stop, record, loop, tracks and devices."});
  return v;
}

Template laidOut(const Template& t, const std::string& id) {
  Template out = t;
  for (auto& s : out.slots) {
    const int k = numberOf(s.target);
    if (starts(s.target, "@dev:") && (id == "levels" || id == "pan")) s.target = (id == "pan" ? "@pan:" : "@vol:") + std::to_string(k);
    else if (starts(s.target, "@pad:") && id == "live" && k >= 0 && k < 16) s.target = std::string("@cmd:") + kPadCommands[k];
    else if (starts(s.target, "@vol:") && id == "levels") s.target = "@pan:" + std::to_string(k);  // faders give the levels up
  }
  return out;
}

std::vector<Ready> deckLayouts(const decks::Model& m) {
  std::vector<Ready> v = {{"standard", "Standard", "Transport and editing first."}};
  if (decks::starter(m).pages > 1) v.push_back({"mix", "Tracks first", "Select, mute, solo and arm first."});
  if (decks::starter(m).pages > 2) v.push_back({"edit", "Editing first", "Clips and views first."});
  return v;
}

decks::Layout deckLayout(const decks::Model& m, const std::string& id) {
  decks::Layout l = decks::starter(m);
  const int front = id == "mix" ? 1 : id == "edit" ? 2 : 0;
  if (!front || front >= l.pages) return l;
  decks::Layout out;
  out.pages = l.pages;
  for (auto& [slot, action] : l.on) {
    decks::Slot s = slot;
    s.page = s.page == front ? 0 : s.page == 0 ? front : s.page;
    out.on[s] = action;
  }
  return out;
}

bool isKeypad(const MouseDevice& d) {
  if (d.vendor == 0x1532)  // Razer: Nostromo, Orbweaver (2), Tartarus (4)
    for (int p : {0x0111, 0x0113, 0x0207, 0x0201, 0x0208, 0x022b, 0x0244})
      if (d.product == p) return true;
  if (d.vendor == 0x046d && d.product == 0xc21c) return true;  // Logitech G13
  const std::string n = lower(d.name);
  for (const char* w : {"tartarus", "orbweaver", "nostromo", "azeron", "keypad g13"})
    if (n.find(w) != std::string::npos) return true;
  return false;
}

bool isTrackpad(const MouseDevice& d) {
  const std::string n = lower(d.name);
  return n.find("trackpad") != std::string::npos || n.find("touchpad") != std::string::npos;
}

// ============================================================================================ the list
Connected::Connected(AppCore& app, std::function<void()> grown) : fApp(app), fGrown(std::move(grown)) {
  gap(6);
  build();
}
Connected::~Connected() {
  if (ctl::Controllers* c = fApp.controllers()) c->hub().heard.erase(this);
}

void Connected::changed() {
  fStale = true;
  wakeAt(now());
}

std::vector<Connected::Row> Connected::midiRows() {
  std::vector<Row> rows;
  ctl::Controllers* C = fApp.controllers();
  if (!C) return rows;
  Hub& h = C->hub();
  for (auto& d : h.devices()) {
    const std::string name = d->name, profile = d->s ? d->s->profile() : "";
    if (name == "Fortuan") continue;   // our own port for other programs, not a thing on the desk
    Row r;
    r.name = name;
    r.live = d->on && d->halt.empty() && !h.stopped();
    r.used = [&h, name] { Device* x = h.find(name); return x && x->on; };
    r.use = [&h, name](bool on) { h.setOn(name, on); };
    const bool push = profile == "push1";
    auto kind = [&](const std::string& label, const std::string& id) {
      r.picks.push_back({label, h.worksAs(name) == id, [this, &h, name, id] { h.setWorksAs(name, id); changed(); }});
    };
    if (push) {
      r.info = "Push 1: Fortuan's own layout, ready.";
      r.button = "Push editor";
    } else if (profile == "mcu" || profile == "hui") {
      r.info = "Mixing surface: faders, knobs, transport and automation ready.";
      r.picks.push_back({"Send Values Back (Faders, Lights)", h.surface(name), [this, &h, name] { h.setSurface(name, !h.surface(name)); changed(); }});
      r.button = profile == "mcu" ? "Mackie Control" : "HUI";
      kind("Automatic, by its name", "");
      kind("Keyboard or controller", "generic");
      kind("Mackie Control", "mcu");
      kind("HUI", "hui");
    } else if (profile == "grid") {
      r.info = "Pads: clips and song parts. Arrows move the grid.";
      r.picks.push_back({"Send Values Back (Faders, Lights)", h.surface(name), [this, &h, name] { h.setSurface(name, !h.surface(name)); changed(); }});
      for (auto& [id, label] : Grid::kinds())
        if (id == (h.worksAs(name).empty() ? h.looksLike(name) : h.worksAs(name))) r.button = label;
      kind("Automatic, by its name", "");
      kind("Keyboard or controller", "generic");
      for (auto& [id, label] : Grid::kinds()) kind(label, id);
    } else {
      Templates& T = h.templates();
      const std::string used = T.inUse(name);
      const Template* t = T.find(used);
      if (!t) t = T.match(name);
      std::string now;
      if (t && t->ready()) {
        const frame::Json kept = h.prefs() ? h.prefs()->get("midi.layout") : frame::Json();
        const std::string chosen = used.empty() ? "keys" : kept.get(name, "play");
        for (auto& l : keyboardLayouts(*t)) {
          const std::string id = l.id, tid = t->id;
          r.picks.push_back({l.name, chosen == id, [this, name, tid, id] { useKeyboardLayout(name, tid, id); }});
          if (chosen == id) now = l.name, r.info = l.info;
        }
        r.picks.push_back({"Keys only", chosen == "keys", [this, name, tid = t->id] { useKeyboardLayout(name, tid, "keys"); }});
        if (chosen == "keys") now = "Keys only", r.info = "Keys play selected track.";
      } else {
        now = used.empty() ? "Keys" : "My knobs";
        r.info = used.empty() ? "Keys and pads play selected track." : "Keys play. Knobs as set up.";
        r.picks.push_back({"Set up knobs by moving them", false, [&T, name] { T.guide(name, "g88"); }});
      }
      r.button = now.empty() ? "Layout" : now;
      if (!d->outId.empty()) r.picks.push_back({"Send Values Back (Faders, Lights)", h.surface(name), [this, &h, name] { h.setSurface(name, !h.surface(name)); changed(); }});
      r.picks.push_back({"-", false, {}});
      kind("Automatic, by its name", "");
      kind("Keyboard or controller", "generic");
      kind("Mackie Control", "mcu");
      kind("HUI", "hui");
      for (auto& [id, label] : Grid::kinds()) kind(label, id);
    }
    if (const std::string t = h.keyboardTrack(*d); !t.empty()) r.info = "Plays " + t + ".";  // each keyboard has its own track
    if (!d->halt.empty()) r.info = d->halt == "loop" ? "Stopped: a MIDI loop. Switch it on again to retry." : "Stopped: it sent too much. Switch it on again to retry.";
    else if (h.stopped()) r.info = "All controllers are stopped.";
    else if (!d->on) r.info = "Off.";
    rows.push_back(std::move(r));
  }
  return rows;
}

void Connected::useKeyboardLayout(const std::string& device, const std::string& templateId, const std::string& layout) {
  Hub& h = fApp.controllers()->hub();
  Templates& T = h.templates();
  const Template* base = T.find(templateId);
  if (!base) return;
  if (layout == "keys") T.remove(device);
  else T.apply(device, ctl::laidOut(*base, layout));
  if (frame::Prefs* p = h.prefs()) {
    frame::Json j = p->get("midi.layout");
    if (j.type != frame::Json::Obj) j = frame::Json::object();
    j.set(device, layout == "keys" ? "play" : layout);
    p->set("midi.layout", j);
  }
  changed();
}

std::vector<Connected::Row> Connected::deckRows() {
  std::vector<Row> rows;
  decks::Decks* D = fApp.decks();
  if (!D) return rows;
  for (auto& d : D->devices()) {
    const decks::Model& m = *d->model;
    Row r;
    r.name = m.brand + " " + m.name;
    r.live = d->state == decks::Decks::State::Open;
    r.info = d->state == decks::Decks::State::Program ? "Close " + m.program + " and it works here." :
             d->state == decks::Decks::State::Busy ? "Another program has it." :
             d->state == decks::Decks::State::NotAllowed ? "The computer does not let Fortuan open it." :
             d->state == decks::Decks::State::Off ? "Macro devices are off in Settings." : "Keys and dials ready.";
    const std::string now = decks::writeLayout(D->layout(m));
    r.button = "My own";
    for (auto& l : deckLayouts(m)) {
      const std::string id = l.id;
      const bool on = now == decks::writeLayout(deckLayout(m, id));
      if (on) r.button = l.name;
      r.picks.push_back({l.name, on, [this, &m, id] { useDeckLayout(m, id); }});
    }
    const std::string own = fApp.controllers() && fApp.controllers()->hub().prefs() ? fApp.controllers()->hub().prefs()->get("deck.own").get(m.id, "") : "";
    if (!own.empty()) r.picks.push_back({"My own", r.button == "My own", [this, &m] { useDeckLayout(m, "own"); }});
    r.picks.push_back({"-", false, {}});
    r.picks.push_back({"Change keys\xE2\x80\xA6", false, [this] { fApp.frame().cmds.run("deck.page"); }});
    rows.push_back(std::move(r));
  }
  return rows;
}

// a ready set over the user's own keys keeps theirs, to go back to
void Connected::useDeckLayout(const decks::Model& m, const std::string& layout) {
  decks::Decks* D = fApp.decks();
  frame::Prefs* p = fApp.controllers() ? fApp.controllers()->hub().prefs() : nullptr;
  if (!D) return;
  frame::Json own = p ? p->get("deck.own") : frame::Json();
  if (own.type != frame::Json::Obj) own = frame::Json::object();
  if (layout == "own") {
    D->keep(m, decks::readLayout(m, own.get(m.id, "")));
  } else {
    const std::string now = decks::writeLayout(D->layout(m));
    bool ready = false;
    for (auto& l : deckLayouts(m)) ready |= now == decks::writeLayout(deckLayout(m, l.id));
    if (!ready && p) {
      own.set(m.id, now);
      p->set("deck.own", own);
    }
    if (layout == "standard") D->starterAgain(m);
    else D->keep(m, deckLayout(m, layout));
  }
  changed();
}

void Connected::playKeys(int mode) {
  ui::KeyPiano* k = fApp.keyPiano();
  if (!k) return;
  if (mode < 0) {
    k->setPlay(false);
  } else {
    k->mode = mode;
    if (!k->active()) k->setPlay(true);
    if (mode != 1 && !k->visible()) k->toggleWindow();  // piano keys and pads are clicked too
    k->refresh();
    k->save();
  }
  changed();
}

std::vector<Connected::Row> Connected::otherRows() {
  std::vector<Row> rows;
  if (!fAsked) {  // once, and again when the keyboards change: a mouse's receiver takes a moment to answer
    fAsked = true;
    fMice = fApp.host().mice();
    fKeyboards = fApp.host().keyboards();
    fPads = fApp.host().gamepads();
  }
  ui::KeyPiano* k = fApp.keyPiano();
  const bool plays = k && k->active();
  const int mode = k ? k->keys() : 1;
  auto keys = [&](Row& r) {
    static const char* names[] = {"Piano keys", "Note keys", "Drum pads"};
    r.button = plays ? names[std::clamp(mode, 0, 2)] : "Shortcuts";
    r.picks.push_back({"Shortcuts", !plays, [this] { playKeys(-1); }});
    for (int i : {1, 0, 2}) r.picks.push_back({names[i], plays && mode == i, [this, i] { playKeys(i); }});
  };
  {
    Row r;
    r.name = "Computer keyboard";
    r.info = plays ? "Plays selected track." : "Turn on to play notes with it.";
    keys(r);
    rows.push_back(std::move(r));
  }
  std::vector<std::string> seen;
  auto fresh = [&](const MouseDevice& d) {
    const std::string id = std::to_string(d.vendor) + ":" + std::to_string(d.product);
    if (std::find(seen.begin(), seen.end(), id) != seen.end()) return false;
    seen.push_back(id);
    return true;
  };
  std::vector<MouseDevice> all = fKeyboards;
  all.insert(all.end(), fMice.begin(), fMice.end());
  Playable& P = fApp.playable();
  // a list of the ready layouts of `from`, the one in use on the button
  auto layouts = [&](Row& r, PlayFrom from) {
    const std::string used = P.layout(from);
    for (auto& [id, label] : playLayouts(from)) {
      if (id == used) r.button = label;
      r.picks.push_back({label, id == used, [this, from, id = id] { fApp.playable().setLayout(from, id); changed(); }});
    }
  };
  for (const MouseDevice& d : all) {
    if (!isKeypad(d) || !fresh(d)) continue;
    Row r;
    r.name = d.name.empty() ? "Gaming keypad" : d.name;
    r.info = plays ? "Its keys play notes, as the keyboard does." : "Its keys are shortcuts, as on the keyboard.";
    if (fApp.host().canOwnKeypad(d)) {
      layouts(r, PlayFrom::Keypad);
      const std::string used = P.layout(PlayFrom::Keypad);
      if (used == "pads") r.info = "Buttons of its own: drum pads and transport.";
      if (used == "control") r.info = "Buttons of its own: transport, tracks and devices.";
    } else {
      keys(r);
      r.soon = "Own buttons";
    }
    rows.push_back(std::move(r));
  }
  for (const MouseDevice& d : fPads) {
    if (!fresh(d)) continue;
    Row r;
    r.name = d.name.empty() ? "Game controller" : d.name;
    r.info = "Connected.";
    r.live = false;
    r.soon = "Playing";
    if (fApp.host().canPlayPads()) {
      layouts(r, PlayFrom::GamePad);
      const std::string used = P.layout(PlayFrom::GamePad);
      r.live = used != "off";
      r.info = used == "pads" ? "Buttons play drum pads." : used == "control" ? "Buttons run transport and tracks." : "Off.";
      r.soon = "Stick playing";
    }
    rows.push_back(std::move(r));
  }
  for (const MouseDevice& d : fMice) {
    if (isKeypad(d) || !fresh(d)) continue;
    const bool pad = isTrackpad(d);
    Row r;
    r.name = pad ? (d.name.empty() ? "Trackpad" : d.name) : mice::nameOf(d);
    r.info = "Clicks play piano keys and drum pads.";
    r.button = "Use";
    r.picks.push_back({"Drum pads to click", plays && mode == 2, [this] { playKeys(2); }});
    r.picks.push_back({"Piano keys to click", plays && mode == 0, [this] { playKeys(0); }});
    if (pad && fApp.host().canPlayFingers()) {
      const bool on = P.fingers();
      if (on) r.info = "Fingers play 4 by 4 drum pads. Esc ends.", r.button = "Finger Pads";
      r.picks.push_back({"Finger Drum Pads", on, [this, on] { fApp.playable().setLayout(PlayFrom::Fingers, on ? "off" : "pads"); changed(); }});
    } else if (pad) {
      r.soon = "Finger playing";
    }
    rows.push_back(std::move(r));
  }
  return rows;
}

std::string Connected::signature(const std::vector<Row>& a, const std::vector<Row>& b) const {
  std::string s;
  for (auto* v : {&a, &b})
    for (const Row& r : *v) {
      s += r.name + "|" + r.info + "|" + r.button + "|" + (r.live ? "1" : "0");
      for (auto& p : r.picks) s += p.on ? '1' : '0';
      s += "\n";
    }
  return s;
}

void Connected::addRow(const Row& r) {
  View* box = add<View>();
  box->gap(2);
  View* top = box->add<View>();
  top->row().alignItems(1).gap(8);
  fDots[r.name] = top->add<Lamp>(r.live);
  top->add<Label>(r.name, 2, Label::Ink)->lines(1).grow().shrink(1);
  if (r.used) top->add<ui::Toggle>(r.used(), r.use)->tip = "Use this device";
  if (!r.button.empty()) {
    Button* b = top->add<Button>(r.button);
    const std::string name = r.name;
    if (r.picks.empty()) {
      b->onClick = [this] {
        if (ctl::Controllers* c = fApp.controllers()) c->openPushEditor();
      };
    } else {
      b->drop();
      b->onClick = [this, b, name] {
        std::vector<MenuItem> v;
        for (const Pick& p : fPicks[name]) {
          if (p.name == "-") { v.push_back({"-"}); continue; }
          // the list may outlive the row: built again when something is plugged in
          MenuItem m{p.name, [here = std::weak_ptr<bool>(fHere), run = p.run] { if (!here.expired() && run) run(); }};
          m.check = true;
          m.checked = p.on;
          v.push_back(m);
        }
        const SkRect at = b->winRect();
        if (window()) ui::openMenu(*window(), v, {at.left(), at.bottom() + 2});
      };
    }
  }
  if (!r.info.empty()) {
    Label* l = box->add<Label>(r.info, 1, Label::Mut);
    l->lines(2);
    YGNodeStyleSetMargin(l->node(), YGEdgeLeft, 18);
  }
  if (!r.soon.empty()) box->add<ui::SoonRow>(r.soon, r.soon == "Own buttons" ? "Apart from your main keyboard" : r.soon == "Playing" ? "Sticks and buttons make sound" : r.soon == "Stick playing" ? "Sticks bend and move sound" : "Fingers on trackpad itself");
}

void Connected::build() {
  if (ctl::Controllers* c = fApp.controllers()) {
    c->hub().heard[this] = [this](const std::string& dev) {
      if (fHeard.count(dev)) return;
      fHeard[dev] = -1;
      wakeAt(now() + 0.03);
    };
  }
  std::vector<Row> a = midiRows(), decks = deckRows(), b = otherRows();
  a.insert(a.end(), decks.begin(), decks.end());
  fSig = signature(a, b);
  clearChildren();
  fDots.clear();
  fNames.clear();
  fPicks.clear();
  add<Label>("Controllers", 2, Label::Ink, 600);
  if (a.empty()) add<Label>("No controller connected. Plug one in: it works by itself.", 1, Label::Mut)->lines(2);
  for (const Row& r : a) fNames.push_back(r.name), fPicks[r.name] = r.picks, addRow(r);
  add<Label>("Also playable", 2, Label::Ink, 600);
  for (const Row& r : b) fNames.push_back(r.name), fPicks[r.name] = r.picks, addRow(r);
  relayout();
  wakeAt(now() + 1.5);  // plugged and unplugged things show by themselves
}

bool Connected::choose(const std::string& device, const std::string& layout) {
  for (const Pick& p : fPicks[device])
    if (p.name == layout && p.run) {
      auto run = p.run;
      run();
      return true;
    }
  return false;
}

void Connected::wake(double t) {
  // a lamp that heard something: bright, then back
  bool lamps = false;
  for (auto it = fHeard.begin(); it != fHeard.end();) {
    auto dot = fDots.find(it->first);
    Lamp* l = dot == fDots.end() ? nullptr : static_cast<Lamp*>(dot->second);
    if (it->second < 0) it->second = t + 0.25;
    const bool on = t < it->second;
    if (l && l->flash != on) l->flash = on, l->invalidate();
    if (on) lamps = true, ++it;
    else it = fHeard.erase(it);
  }
  if (lamps) wakeAt(t + 0.26);
  const std::vector<MouseDevice> keyboards = fApp.host().keyboards(), pads = fApp.host().gamepads();
  if (keyboards != fKeyboards || pads != fPads) fAsked = false, fApp.playable().apply();
  std::vector<Row> a = midiRows(), decks = deckRows(), b = otherRows();
  a.insert(a.end(), decks.begin(), decks.end());
  if (fStale || signature(a, b) != fSig) {
    fStale = false;
    build();
    if (fGrown) fGrown();
    return;
  }
  wakeAt(t + 1.5);
}

}  // namespace fn::ctl
