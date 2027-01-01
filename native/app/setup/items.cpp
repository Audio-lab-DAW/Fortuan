// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the questions of the setup and the settings they write (items.h).
#include "setup/items.h"

#include "mice/hands.h"

#include <algorithm>
#include <array>
#include <map>

#include "arrange/arrange.h"
#include "arrange/hdr_layout.h"
#include "arrange/mouse_tools.h"
#include "core/app_core.h"
#include "ease/key_sets.h"
#include "frame/settings.h"
#include "picker/picker.h"

namespace fn::setup {

using frame::Json;

namespace {
#ifdef __APPLE__
constexpr const char* kSizeKeys = "⌘+ and ⌘−";  // said beside Size: the keys do it too (Ilja, 31 Dec 2026)
#else
constexpr const char* kSizeKeys = "Ctrl+ and Ctrl−";
#endif
Option O(const char* value, const char* label, std::vector<std::pair<std::string, Json>> w = {}) { return {value, label, std::move(w)}; }
// options that are the values of one setting
std::vector<Option> of(const char* id, std::vector<std::pair<const char*, const char*>> v) {
  std::vector<Option> o;
  for (auto& [value, label] : v) o.push_back(O(value, label, {{id, Json(std::string(value))}}));
  return o;
}
std::vector<Option> numbers(const char* id, std::vector<std::pair<double, const char*>> v) {
  std::vector<Option> o;
  for (auto& [n, label] : v) {
    std::string t = std::to_string(n);
    while (t.back() == '0') t.pop_back();
    if (t.back() == '.') t.pop_back();
    o.push_back(O(t.c_str(), label, {{id, Json(n)}}));
  }
  return o;
}
const Json kOn(true), kOff(false);
Json S(const char* s) { return Json(std::string(s)); }

std::vector<Option> rows(std::vector<std::array<const char*, 3>> v) {
  std::vector<Option> o;
  for (auto& [value, label, order] : v) o.push_back(O(value, label, {{"layout.order", S(order)}, {"layout.headersRight", Json(std::string(value) == "right")}}));
  return o;
}

std::vector<Item> make() {
  std::vector<Item> v;
  auto add = [&](const char* id, const char* name, std::vector<Option> o, const char* def, const char* later, const char* spot = "", const char* when = "", int shown = 9) {
    v.push_back({id, name, std::move(o), def, later, spot, when, shown});
  };
  std::vector<Option> keys;
  for (auto& s : ease::keySets()) keys.push_back(O(s.id, s.name, {{"keys.set", Json(std::string(s.id))}}));
  for (auto& o : keys) if (o.value == "fortuan") o.label = "Nothing yet";
  add("keys", "Program", keys, "fortuan", "Settings > Shortcuts", "", "", 5);
  std::vector<Option> themes = of("look.theme", {{"dark", "Dark"}, {"bright-dark", "Bright dark"}, {"light", "Light"}});
  for (const std::string& id : ui::Theme::ids())
    if (id != "dark" && id != "bright-dark" && id != "light") themes.push_back({id, ui::Theme::load(id).name, {{"look.theme", Json(id)}}});
  add("theme", "Theme", themes, "dark", "View > Theme", "", "", 3);
  add("zoom", "Size", numbers("look.zoom", {{.8, "Small"}, {1, "Normal"}, {1.25, "Large"}, {1.5, "Larger"}}), "1", kSizeKeys);
  add("density", "Row height", of("look.density", {{"dense", "Dense"}, {"today", "Medium"}, {"roomy", "Roomy"}}), "dense", "Drag a track's lower edge");
  add("hdr", "Track controls", {O("min", "Few"), O("std", "Normal"), O("mix", "Mixing"), O("all", "All")}, "std", "Settings > Layout");
  add("layout", "Layout", rows({{"classic", "Classic", "arr,fx,tr,map"}, {"maptop", "Map on top", "map,arr,fx,tr"}, {"focus", "Focus", "arr,tr,map,fx"},
                                {"live", "Like Ableton", "tr,map,arr,fx"}, {"cubase", "Like Cubase", "tr,arr,fx,map"}, {"right", "Headers right", "arr,fx,tr,map"}}),
      "classic", "Settings > Layout", "", "", 3);
  add("picker", "Tools", {O("bar", "Tool Bar"), O("half", "Half circle"), O("logic", "Logic Style")}, "half", "Settings > Shortcuts");
  add("trigger", "Opens with", {O("middle", "Middle button"), O("side", "Side button"), O("key", "Hold Q")}, "middle", "Settings > Shortcuts", "", "picker=half");
  add("labels", "Half circle shows", {O("mix", "Smart mix"), O("icons", "Icons"), O("text", "Words"), O("both", "Both")}, "mix", "Settings > Shortcuts", "", "picker=half");
  add("noteplace", "Write notes", of("notes.place", {{"clip", "Inside clip"}, {"window", "In own window"}, {"last", "As last time"}}), "last", "Button on note editor");
  add("output", "Speakers", {}, "", "Settings > Audio", "", "", 3);
  add("input", "Microphone", {}, "", "Settings > Audio", "", "", 3);
  add("browser", "Browser", {O("left", "Left"), O("right", "Right"), O("float", "Own window")}, "left", "Buttons in its title");
  std::vector<Option> map;
  for (auto& [id, name] : {std::pair{"bottom", "Bottom"}, {"top", "Top"}, {"left", "Left"}, {"right", "Right"}}) map.push_back(O(id, name, {{"layout.mapSide", S(id)}, {"layout.map", kOn}}));
  map.push_back(O("off", "Off", {{"layout.map", kOff}}));
  add("map", "Map", map, "bottom", "Right-click Map", "transport.map");
  add("mixbtn", "Mixer button", of("look.mixerButton", {{"skyline", "Skyline"}, {"sliders", "Sliders"}, {"line", "Line"}, {"faders", "Faders"}}), "skyline", "Settings > Layout");
  add("islands", "Transport bar", {O("0", "One bar", {{"look.barIslands", kOff}}), O("1", "Three islands", {{"look.barIslands", kOn}})}, "0", "Settings > Layout");
  add("trackcol", "Track colour", of("look.trackColour", {{"pureLight", "Pure light"}, {"deep", "Deeper"}, {"full", "Full"}}), "pureLight", "Settings > Look");
  add("clipfill", "Clip colour", of("look.clipFill", {{"pure", "Pure light"}, {"head", "Strong header"}, {"full", "Full colour"}}), "pure", "Settings > Look");
  add("grid", "Grid lines", numbers("look.gridBright", {{10, "Faint"}, {18, "Normal"}, {60, "Bright"}}), "18", "Settings > Look");
  add("snap", "Snap", of("arrange.snap", {{"auto", "Smart"}, {"bar", "Bar"}, {"off", "Off"}}), "auto", "Grid button over tracks", "top.snap");
  add("screen", "Kind of screen", of("screen.kind", {{"lcd", "LCD"}, {"qdoled", "QD-OLED"}, {"lgoled", "LG OLED"}, {"auto", "Not sure"}}), "auto", "Settings > Look");
  add("scroll", "Zoom", of("arrange.zoomStyle", {{"picture", "Like a picture"}, {"wide", "Wider only"}}), "picture", "Settings > Arrange");
  add("around", "Zoom around", of("arrange.zoomAround", {{"mouse", "Mouse"}, {"playhead", "Playhead"}}), "mouse", "Settings > Arrange");
  add("righttool", "Right button", {O("menu", "Menu", {{"arrange.toolRight", S("")}}), O("pencil", "Pencil", {{"arrange.toolRight", S("pencil")}}),
                                    O("eraser", "Eraser", {{"arrange.toolRight", S("eraser")}}), O("scissors", "Scissors", {{"arrange.toolRight", S("scissors")}})},
      "menu", "Right tool button", "top.toolRight");
  add("hand", "In your hand", of("pointer.tool", {{"tool", "Tool itself"}, {"arrow", "Arrow with tool"}}), "tool", "Settings > Look");
  v.back().options.push_back(O("always", "Always an arrow", {{"pointer.tool", S("off")}}));
  add("middlec", "Middle C", of("look.middleC", {{"3", "C3"}, {"4", "C4"}}), "3", "Settings > Look");
  add("notecon", "Note contrast", of("look.noteContrast", {{"soft", "Soft"}, {"medium", "Medium"}, {"strong", "Strong"}}), "soft", "Settings > Look");
  add("stop", "After Stop", of("arrange.stop", {{"start", "Back to start"}, {"stay", "Stay there"}}), "start", "Settings > Arrange");
  add("follow", "Follow playhead", {O("off", "Off", {{"arrange.follow", kOff}}), O("page", "Page by page", {{"arrange.follow", kOn}, {"arrange.followMode", S("page")}}),
                           O("centre", "Centred", {{"arrange.follow", kOn}, {"arrange.followMode", S("center")}})}, "page", "Right-click playhead");
  add("playhead", "Playhead", of("arrange.phColor", {{"white", "White"}, {"blue", "Blue"}, {"orange", "Orange"}}), "white", "Right-click playhead");
  add("countin", "Count-in", {O("0", "Off", {{"midi.countIn", kOff}}), O("1", "1 bar", {{"midi.countIn", kOn}, {"midi.countBars", S("1")}}),
                              O("2", "2 bars", {{"midi.countIn", kOn}, {"midi.countBars", S("2")}})}, "0", "Right-click metronome", "transport.metronome");
  add("click", "Metronome sound", of("midi.clickSound", {{"click", "Click"}, {"wood", "Wood block"}, {"beep", "Beep"}, {"sticks", "Sticks"}}), "click", "Right-click metronome", "transport.metronome");
  v.back().options.push_back(O("cowbell", "Cowbell", {{"midi.clickSound", S("bell")}}));
  add("early", "Sound before Record", of("rec.early", {{"0", "Off"}, {"30", "30 s"}, {"60", "1 min"}}), "30", "Settings > Audio");
  add("takes", "Loop recording", {O("takes", "New take", {{"midi.takesOverdub", kOff}}), O("add", "Add to one take", {{"midi.takesOverdub", kOn}})}, "takes", "Right-click Record", "transport.record");
  add("buffer", "Buffer", of("audio.buffer", {{"auto", "Automatic"}, {"128", "128"}, {"512", "512"}}), "auto", "Settings > Audio");
  add("autosave", "Save by itself", {O("0", "Off", {{"project.autosave", kOff}}), O("2", "Every 2 min", {{"project.autosave", kOn}, {"project.autosaveMin", Json(2)}}),
                                     O("10", "Every 10 min", {{"project.autosave", kOn}, {"project.autosaveMin", Json(10)}})}, "2", "Settings > Project");
  add("opening", "At start", {O("last", "Last song", {{"general.restoreSession", kOn}, {"general.startScreen", kOff}}), O("empty", "Empty song", {{"general.restoreSession", kOff}, {"general.startScreen", kOff}}),
                              O("screen", "Start screen", {{"general.restoreSession", kOff}, {"general.startScreen", kOn}})}, "last", "Settings > General");
  add("tips", "Help on screen", {O("on", "On", {{"general.tooltips", kOn}, {"general.hints", kOn}}), O("off", "Off", {{"general.tooltips", kOff}, {"general.hints", kOff}})}, "on", "Settings > General");
  add("motion", "Movement", {O("full", "Full", {{"look.reduceMotion", kOff}}), O("less", "Less", {{"look.reduceMotion", kOn}})}, "full", "Settings > General");
  add("colourblind", "Colour blindness", {O("off", "Off", {{"look.safe", kOff}}), O("on", "Safe colours", {{"look.safe", kOn}})}, "off", "Settings > Look");
  add("energy", "Energy saver", of("energy.mode", {{"off", "Off"}, {"auto", "Auto"}, {"on", "On"}}), "off", "CPU button", "transport.performance");
  return v;
}
const std::vector<Item>& items() { static const std::vector<Item> v = make(); return v; }

const std::vector<Chapter>& chapters() {
  static const std::vector<Chapter> v = {
      {"look", "Look", {"zoom", "screen", "motion", "colourblind"}},
      {"layout", "Layout", {"map", "browser", "islands", "mixbtn"}},
      {"tracks", "Tracks", {"density", "trackcol"}},
      {"clips", "Clips", {"clipfill", "grid", "snap"}},
      {"mouse", "Mouse", {"trigger", "labels", "righttool", "hand", "scroll", "around"}},
      {"notes", "Notes", {"middlec", "notecon"}},
      {"play", "Playing", {"stop", "follow", "playhead"}},
      {"rec", "Recording", {"countin", "click", "takes", "early"}},
      {"sound", "Sound", {"buffer"}},
      {"files", "Songs and help", {"opening", "autosave", "tips", "energy"}}};
  return v;
}

// the settings of the items that write more than plain values
constexpr const char *kHdr = "arrange.hdr.layout", *kPlace = "browser.place", *kFloat = "browser.float";

// ---- the tools: the way of the top bar, and the half circle at the pointer
const picker::Picker* half(AppCore& app) { return app.picker() ? app.picker()->sets().find("tools") : nullptr; }
void setHalf(AppCore& app, const std::function<void(picker::Picker&)>& f) {
  if (!app.picker()) return;
  picker::Sets s = app.picker()->sets();
  for (auto& p : s.all) if (p.id == "tools") f(p);
  app.picker()->set(std::move(s));
}
ui::MouseTrigger triggerFor(const std::string& v) { return v == "side" ? ui::MouseTrigger{0, 3} : v == "key" ? ui::holdOf(Key::Q) : ui::MouseTrigger{0, 2}; }
bool same(const ui::MouseTrigger& a, const ui::MouseTrigger& b) { return a.mods == b.mods && a.button == b.button; }

// (the ways of the top bar come with the Tool Picker's second part; without it the setup offers the other two)
template <class A> constexpr bool kWays = requires(A* a) { a->toolWay(); a->setToolWay("bar"); };
template <class A> std::string wayOf(A* a) { if constexpr (kWays<A>) return a->toolWay(); else return "bar"; }
template <class A> void setWay(A* a, const std::string& v) { if constexpr (kWays<A>) a->setToolWay(v); }

std::string toolsNow(AppCore& app) {
  if (app.arrangement() && wayOf(app.arrangement()) == "logic") return "logic";
  const picker::Picker* p = half(app);
  return p && p->hasTrigger() ? "half" : "bar";
}
void setTools(AppCore& app, const std::string& v) {
  if (app.arrangement()) setWay(app.arrangement(), v == "logic" ? "logic" : "bar");
  setHalf(app, [&](picker::Picker& p) {
    if (v != "half") { p.on = picker::Picker::noTrigger(); return; }
    if (!p.hasTrigger()) p.on = triggerFor(defOf(item("trigger")));
    if (p.shape != picker::Shape::Half) picker::setShape(p, picker::Shape::Half);
  });
}

bool holds(const frame::Prefs& p, const Option& o) {
  if (o.writes.empty()) return false;
  for (auto& [id, v] : o.writes) if (p.get(id).dump() != v.dump()) return false;
  return true;
}
}  // namespace

const std::vector<Chapter>& chapterList() { return chapters(); }

const std::vector<Step>& steps() {
  static const std::vector<Step> v = {
      {"you", "You", "What have you used before?", "you", {"keys", "theme"}, {"look"}},
      {"tracks", "Tracks", "What do you want on a track?", "song", {"hdr", "layout"}, {"tracks", "layout", "clips"}},
      {"tools", "Tools and notes", "Tools and notes", "song", {"picker", "noteplace"}, {"mouse", "notes", "play"}},
      {"sound", "Sound", "Is your sound right?", "sound", {"output", "input"}, {"rec", "sound", "files"}}};
  return v;
}
const std::vector<Group>& groups() {
  static const std::vector<Group> v = {{"you", "You"}, {"song", "Song"}, {"sound", "Sound"}};
  return v;
}

const Item& item(const std::string& id) {
  for (auto& i : items()) if (i.id == id) return i;
  static const Item none;
  return none;
}

bool counts(AppCore& app, const Item& i) {
  if (i.id == "screen") return app.frame().screens.asks();
  const size_t eq = i.when.find('=');
  return eq == std::string::npos || valueOf(app, item(i.when.substr(0, eq))) == i.when.substr(eq + 1);
}

std::string defOf(const Item& i) { return i.id == "trigger" && hands::current().padOnly() ? std::string("key") : std::string(i.def); }

std::vector<Option> optionsOf(AppCore& app, const Item& i) {
  // only what this hand can do (mice/hands.h): no wheel button on a trackpad, no side button on a mouse without one
  if (const hands::Hands& h = hands::current(); h.told()) {
    if (i.id == "trigger") {
      std::vector<Option> o;
      for (Option q : i.options) {
        if (h.padOnly() && q.value != "key") continue;
        if (q.value == "side") {
          if (h.extra == 0) continue;
          if (const std::string own = hands::buttonName(3); !own.empty()) q.label = own;
        }
        o.push_back(std::move(q));
      }
      return o;
    }
    if (i.id == "around" && h.padOnly()) {
      std::vector<Option> o = i.options;
      o[0].label = "Pointer";
      return o;
    }
  }
  if (i.id == "picker" && !kWays<ui::ArrangeScreen>) return {i.options[0], i.options[1]};
  if (i.id == "zoom" && !app.frame().screens.info().id.empty()) {  // small, normal and large for this screen
    const frame::Screens& S = app.frame().screens;
    std::vector<Option> o = i.options;
    for (auto& q : o) for (auto& [id, v] : q.writes) v = Json(S.step(v.num() * S.normal()));
    return o;
  }
  if (i.id != "output" && i.id != "input") return i.options;
  const std::string id = i.id == "output" ? "audio.output" : "audio.input", now = app.frame().prefs.text(id);
  std::vector<Option> o = {{"", "System default", {{id, Json(std::string())}}}};
  bool there = now.empty();
  for (const std::string& c : frame::settingChoices()[id]) {
    const size_t bar = c.find('|');
    const std::string v = c.substr(0, bar);
    if (v.empty()) continue;
    if (v == now) there = true;
    o.push_back({v, bar == std::string::npos ? v : c.substr(bar + 1), {{id, Json(v)}}});
  }
  if (!there) o.push_back({now, frame::settingText(id, Json(now)), {{id, Json(now)}}});  // unplugged now
  return o;
}

std::string valueOf(AppCore& app, const Item& i) {
  const frame::Prefs& P = app.frame().prefs;
  if (i.id == "picker") return toolsNow(app);
  if (i.id == "trigger") {
    const picker::Picker* p = half(app);
    for (auto& o : i.options) if (p && same(p->on, triggerFor(o.value))) return o.value;
    return "";
  }
  if (i.id == "labels") {
    const picker::Picker* p = half(app);
    return !p ? "" : p->labels == picker::Labels::Icons ? "icons" : p->labels == picker::Labels::Text ? "text" : p->labels == picker::Labels::Both ? "both" : "mix";
  }
  if (i.id == "hdr") {
    if (!app.arrangement()) return "";
    const std::string now = app.arrangement()->hdr.norm.json().dump();
    for (auto& o : i.options) if (ui::HdrLayout::from(ui::HdrLayout::preset(o.value).json()).json().dump() == now || ui::HdrLayout::preset(o.value).json().dump() == now) return o.value;
    return "";
  }
  if (i.id == "browser") return P.text(kFloat).rfind("1", 0) == 0 ? "float" : P.text(kPlace).rfind("right", 0) == 0 ? "right" : "left";
  for (auto& o : optionsOf(app, i)) if (holds(P, o)) return o.value;
  return "";
}

std::string labelOf(AppCore& app, const Item& i, const std::string& value) {
  for (auto& o : optionsOf(app, i)) if (o.value == value) return o.label;
  return "Your own";
}

void choose(AppCore& app, const Item& i, const std::string& v) {
  frame::Prefs& P = app.frame().prefs;
  if (i.id == "picker") setTools(app, v);
  else if (i.id == "trigger") setHalf(app, [&](picker::Picker& p) { p.on = triggerFor(v); });
  else if (i.id == "labels") setHalf(app, [&](picker::Picker& p) { p.labels = v == "icons" ? picker::Labels::Icons : v == "text" ? picker::Labels::Text : v == "both" ? picker::Labels::Both : picker::Labels::Mix; });
  else if (i.id == "hdr") {
    if (!app.arrangement()) return;
    ui::HdrLayouts h = app.arrangement()->hdr;
    h.norm = ui::HdrLayout::preset(v);
    if (h.json().dump() == ui::HdrLayouts().json().dump()) P.reset(kHdr);
    else P.set(kHdr, h.json());
  } else if (i.id == "browser") {
    const std::string was = P.text(kFloat);
    const size_t rest = was.find(' ');
    const std::string size = rest == std::string::npos ? "" : was.substr(rest);
    if (v == "float") { P.set(kFloat, Json("1" + size)); return; }
    if (was.rfind("1", 0) == 0) { if (size.empty()) P.reset(kFloat); else P.set(kFloat, Json("0" + size)); }
    std::string p = P.text(kPlace);
    const size_t w = p.find(' ');
    const std::string to = v + (w == std::string::npos ? "" : p.substr(w));
    if (to == "left") P.reset(kPlace); else P.set(kPlace, Json(to));
  } else {
    for (auto& o : optionsOf(app, i))
      if (o.value == v) for (auto& [id, j] : o.writes) P.set(id, j);
  }
}

void putBack(AppCore& app, const Item& i) {
  frame::Prefs& P = app.frame().prefs;
  if (i.id == "picker" || i.id == "trigger" || i.id == "labels") choose(app, i, defOf(i));
  else if (i.id == "hdr") P.reset(kHdr);
  else if (i.id == "zoom") P.reset("look.zoom");  // this screen's usual size (Screens::begin), not 100 %
  else if (i.id == "browser") { P.reset(kPlace); P.reset(kFloat); }
  else for (auto& o : optionsOf(app, i)) for (auto& [id, j] : o.writes) P.reset(id);
}

bool changed(AppCore& app, const Item& i) { return counts(app, i) && valueOf(app, i) != defOf(i); }

std::vector<std::string> moreOf(AppCore& app, const Step& s) {
  std::vector<std::string> v;
  for (auto& id : s.more)
    for (auto& ch : chapters()) if (ch.id == id) for (auto& k : ch.items) if (counts(app, item(k))) v.push_back(k);
  return v;
}

std::vector<std::string> differing(AppCore& app) {
  std::vector<std::string> v;
  for (auto& g : groups())
    for (auto& id : itemsOf(g.id))
      if (changed(app, item(id)) && std::find(v.begin(), v.end(), id) == v.end()) v.push_back(id);
  return v;
}

std::vector<std::string> itemsOf(const std::string& group) {
  std::vector<std::string> v;
  for (auto& s : steps()) {
    if (s.group != group) continue;
    v.insert(v.end(), s.items.begin(), s.items.end());
    for (auto& id : s.more) for (auto& ch : chapters()) if (ch.id == id) v.insert(v.end(), ch.items.begin(), ch.items.end());
  }
  return v;
}

std::string lookOf(const std::string& program) {
  static const std::map<std::string, std::string> m = {{"live", "studio-ableton"}, {"logic", "studio-logic"}, {"fl", "studio-fl"}, {"cubase", "studio-cubase"},
                                                       {"bitwig", "studio-bitwig"}, {"reaper", "studio-reaper"}, {"protools", "studio-protools"}, {"studioone", "studio-studioone"}};
  auto it = m.find(program);
  const std::vector<std::string> all = ui::Theme::ids();
  return it != m.end() && std::find(all.begin(), all.end(), it->second) != all.end() ? it->second : "";
}

}  // namespace fn::setup
