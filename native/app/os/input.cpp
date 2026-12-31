// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS, Settings > System (os/input.h).
#include "os/input.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/pointers.h"
#include "frame/settings.h"
#include "os/pointer_theme.h"
#include "os/radio.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"

namespace fn::os {
using frame::Json;

uint32_t accelOf(const std::string& id) {
  static const char* const ids[FN_ACCEL_KINDS] = {"off", "mac", "linux", "soft", "two", "fine", "own"};
  for (uint32_t k = 0; k < FN_ACCEL_KINDS; ++k) if (id == ids[k]) return k;
  return FN_ACCEL_OFF;
}

std::string keyName(int k) {
  static const char* const rows[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  static const int from[] = {2, 16, 30, 44};
  for (int r = 0; r < 4; ++r)
    if (k >= from[r] && k < from[r] + (int)std::char_traits<char>::length(rows[r])) return std::string(1, rows[r][k - from[r]]);
  switch (k) {
    case 14: return "Backspace";
    case 15: return "Tab";
    case 28: return "Enter";
    case 42: case 54: return "Shift";
    case 51: return ",";
    case 52: return ".";
    case 57: return "Space";
    default: return "";
  }
}

Input::Input(System& s) : fSys(s), fP(s.app.frame().prefs) {
  const std::string file = stateDir() + "/input";
  const int f = open(file.c_str(), O_RDWR | O_CLOEXEC);
  struct stat st {};
  if (f >= 0 && !fstat(f, &st) && st.st_size == (off_t)sizeof(FnInput)) {
    void* p = mmap(nullptr, sizeof(FnInput), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
    if (p != MAP_FAILED) fMap = static_cast<FnInput*>(p);
  }
  if (f >= 0) close(f);
  if (fMap && fMap->magic != FN_INPUT_MAGIC) fnInputUsual(fMap);
  for (int i = 0; i < FN_OWN_POINTS; ++i) { static const double usual[] = {0.5, 0.7, 1.3, 2.1}; fP.define("sys.own" + std::to_string(i + 1), Json(usual[i])); }
  readSystem();
  fillInputLists();
  frame::settingsExtra()["system"] = [this](ui::View* page) { addInputPage(page, fP, *this); };
  frame::CommandDef c;
  c.id = "sys.forget";
  c.title = "Count double letters from zero";
  c.group = "Settings";
  c.keywords = "keyboard butterfly reset";
  c.run = [this] { forgetDoubled(); };
  fSys.app.frame().cmds.add(c);
  frame::settingLive()["sys.doubled"].value = [this] { return doubledText(); };
  write();
  pointerSoon();
  fObs = fP.observe([this](const std::string& id) { if (id.rfind("sys.", 0) == 0) changed(id); });
}
Radio& Input::radio() { return fSys.radio(); }
Input::~Input() {
  fP.unobserve(fObs);
  frame::settingLive().erase("sys.doubled");
  frame::settingsExtra().erase("system");
  if (!fMap) return;
  fMap->resting = 0;
  ++fMap->turn;
  munmap(fMap, sizeof(FnInput));
}

// What the computer uses already (also a line somebody wrote by hand) is what Settings start from
void Input::readSystem() {
  std::ifstream f(stateDir() + "/disk/data/settings.env");
  std::map<std::string, std::string> m;
  for (std::string l; std::getline(f, l);)
    if (const size_t e = l.find('='); e != std::string::npos && l[0] != '#') m[l.substr(0, e)] = l.substr(e + 1);
  if (!m["KEYBOARD"].empty()) fP.define("sys.layout", Json(m["KEYBOARD"] + (m["KEYBOARD_VARIANT"].empty() ? "" : ":" + m["KEYBOARD_VARIANT"])));
  if (!m["TIMEZONE"].empty()) fP.define("sys.zone", Json(m["TIMEZONE"]));
  if (!m["WIFI"].empty()) fP.define("sys.wifiStart", Json(m["WIFI"] == "on"));
  if (!m["BATTERY_CARE"].empty()) fP.define("sys.batteryCare", Json(m["BATTERY_CARE"] == "on"));
  if (!m["TRACKPAD_TAPS"].empty()) fP.define("sys.taps", Json(m["TRACKPAD_TAPS"] == "on"));  // a start that ended badly switches it off
  if (!m["TRACKPAD_PRESS"].empty()) fP.define("sys.press", Json(m["TRACKPAD_PRESS"]));
  if (!m["TRACKPAD_FEEL"].empty()) fP.define("sys.feel", Json(m["TRACKPAD_FEEL"]));
  if (!m["POINTER"].empty()) fP.define("sys.pointer", Json(m["POINTER"]));
  if (!m["FANS"].empty()) fP.define("sys.fans", Json(m["FANS"]));
}

FnInput Input::now() const {
  if (fMap) return *fMap;
  FnInput n;
  fnInputUsual(&n);
  return n;
}

std::string Input::livePick() const {
  const std::string k = fP.text("sys.accelLive");
  return fLive && k != "same" ? k : fP.text("sys.accelKind");
}

void Input::scale(float pixels) {
  if (!fMap || !(pixels >= 0.5f && pixels <= 5) || pixels == fMap->scale) return;
  fMap->scale = pixels;
  keepSoon();
}

void Input::write() {
  if (!fMap) return;
  FnInput& m = *fMap;
  // the slider's middle is the speed a Mac comes with, its end macOS's quickest. The other kinds of acceleration: the middle is
  // "as it is", the ends a quarter and four times
  auto track = [this](const char* id, double usual) { const double v = std::clamp(fP.number(id), 0.0, 100.0) / 50; return (float)(v <= 1 ? usual * v : usual + (3 - usual) * (v - 1)); };
  auto times = [this](const char* id) { return (float)std::pow(4.0, std::clamp(fP.number(id), 0.0, 100.0) / 50 - 1); };
  const uint32_t kind = accelOf(livePick());
  m.to[FN_PAD] = {times("sys.padSpeed"), fP.flag("sys.padAccel") ? kind : (uint32_t)FN_ACCEL_OFF, fP.flag("sys.padNatural"), 1, track("sys.padSpeed", 0.6875)};
  if (m.to[FN_PAD].accel == FN_ACCEL_MAC) m.to[FN_PAD].speed = 1;
  m.scrollTrack = track("sys.scrollSpeed", 0.3125);
  // a mouse says no word about its dots an inch (400 to 30000), so its slider reaches further down than macOS's: a fifth of the way
  // is macOS's slowest, which is what Ilja has on this mouse there; under it down to a tenth of that, over it up to macOS's quickest
  const double mouse = std::clamp(fP.number("sys.mouseTrack"), 0.0, 100.0), less = mouse < 20 ? std::pow(10.0, mouse / 20 - 1) : 1;
  const uint32_t mouseKind = fP.flag("sys.mouseAccel") ? kind : (uint32_t)FN_ACCEL_OFF;
  m.to[FN_MOUSE] = {(float)(mouseKind == FN_ACCEL_MAC ? less : std::clamp(0.25 * std::pow(5.0, (mouse - 20) / 50), 0.05, 2.0)), mouseKind, fP.flag("sys.mouseNatural"), 1, (float)(std::max(0.0, mouse - 20) / 80 * 3)};
  for (int i = 0; i < FN_OWN_POINTS; ++i) m.own[i] = (float)std::clamp(fP.number("sys.own" + std::to_string(i + 1)), 0.1, 4.0);
  m.tap = fP.flag("sys.tap");
  m.grab = fP.flag("sys.grab");
  m.resting = fTyping && fP.flag("sys.palm");
  m.fix = fP.flag("sys.fix");
  m.fixMs = (uint32_t)std::clamp(fP.number("sys.fixMs"), 15.0, 90.0);
  // a key that doubles again and again needs longer than the others: half as long again
  for (int k = 0; k < 256; ++k) m.keyMs[k] = m.doubled[k] >= 20 ? (uint8_t)std::min(110u, m.fixMs * 3 / 2) : 0;
  ++m.turn;
}

void Input::look() {
  const bool live = fSys.onStage(), typing = [this] {
    ui::View* v = fSys.app.ui().focused();
    return v && v->typing();
  }();
  if (live == fLive && typing == fTyping) return;
  if (live != fLive) fSys.radio().stage(live);
  fLive = live;
  fTyping = typing;
  write();
}

void Input::changed(const std::string& id) {
  if (id == "sys.repeatWait" || id == "sys.repeatRate") *fRepeat = true;
  write();
  keepSoon();
  if (id == "sys.grab") say("TOUCH_GRAB", fP.flag(id) ? "on" : "off");  // which number of fingers changes the desktop
  else if (id == "sys.zone") say("TIMEZONE", fP.text(id));
  else if (id == "sys.wifiStart") say("WIFI", fP.flag(id) ? "on" : "off");
  else if (id == "sys.batteryCare") say("BATTERY_CARE", fP.flag(id) ? "on" : "off");
  else if (id == "sys.press") say("TRACKPAD_PRESS", fP.text(id));
  else if (id == "sys.feel") say("TRACKPAD_FEEL", fP.text(id));
  else if (id == "sys.taps") say("TRACKPAD_TAPS", fP.flag(id) ? "on" : "off");
  else if (id == "sys.pointer") say("POINTER", fP.text(id));
  else if (id.rfind("sys.look", 0) == 0) pointerSoon();
  else if (id == "sys.fans") say("FANS", fP.text(id));
  else if (id == "sys.layout") {
    const std::string v = fP.text(id);
    const size_t c = v.find(':');
    say("KEYBOARD", v);
    runTool({"setxkbmap", "-layout", v.substr(0, c), "-variant", c == std::string::npos ? "" : v.substr(c + 1)}, false, nullptr);
  }
}

void Input::say(const std::string& key, const std::string& value) {
  runTool({systemTool("settings"), "put", key, value}, true, [this, key, alive = std::weak_ptr<int>(fKeep)](bool ok, std::string why) {
    if (ok || alive.expired()) return;
    fSys.app.ui().notify("System did not take that: " + (why.empty() ? "no answer" : why), 3);
    if (key == "BATTERY_CARE") fP.set("sys.batteryCare", Json(false));
  });
}

// A slider writes many times a second: the file on the disk follows once it has been still for a second
void Input::keepSoon() {
  const int turn = ++*fKeep;
  std::thread([turn, alive = std::weak_ptr<int>(fKeep), repeat = fRepeat, p = &fP] {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    platform::onMain([turn, alive, repeat, p] {
      const auto k = alive.lock();
      if (!k || *k != turn) return;
      runTool({systemTool("settings"), "keep"}, true, nullptr);
      if (!*repeat) return;
      *repeat = false;
      const std::string wait = std::to_string(std::lround(p->number("sys.repeatWait"))), rate = std::to_string(std::lround(p->number("sys.repeatRate")));
      runTool({"xset", "r", "rate", wait, rate}, false, nullptr);
      runTool({systemTool("settings"), "put", "KEY_REPEAT", wait + "," + rate}, true, nullptr);
    });
  }).detach();
}

// Other programs (Web, the question windows) get the same pointer: once the choice has been still for a moment
void Input::pointerSoon() {
  const int turn = ++*fLook;
  std::thread([turn, alive = std::weak_ptr<int>(fLook)] {
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    platform::onMain([turn, alive] {
      if (const auto k = alive.lock(); !k || *k != turn) return;
      std::thread([l = pointerLook()] { writePointerTheme(l, pointerThemeDir()); platform::onMain([] { usePointerTheme(); }); }).detach();
    });
  }).detach();
}

std::string Input::doubledText() const {
  std::vector<std::pair<uint32_t, int>> v;
  if (fMap) for (int k = 0; k < 256; ++k) if (fMap->doubled[k] && !keyName(k).empty()) v.push_back({fMap->doubled[k], k});
  if (v.empty()) return "None";
  std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; });
  std::string s;
  for (size_t i = 0; i < v.size() && i < 4; ++i) s += (i ? ", " : "") + keyName(v[i].second) + " " + std::to_string(v[i].first);
  return s;
}
void Input::forgetDoubled() {
  if (!fMap) return;
  std::fill(std::begin(fMap->doubled), std::end(fMap->doubled), 0u);
  write();
  keepSoon();
}

}  // namespace fn::os
