// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: keypad, game controller and trackpad as instruments (see playable.h).
#include "ctl/playable.h"

#include <algorithm>

#include "core/app_core.h"
#include "ctl/connected.h"
#include "ctl/controllers.h"
#include "keyboard/key_piano.h"

namespace fn::ctl {
namespace {
const char* prefOf(PlayFrom f) { return f == PlayFrom::Keypad ? "play.keypad" : "play.pads"; }
std::string pad(int n) { return "pad:" + std::to_string(n); }
constexpr const char* kControl[] = {"play", "stop", "rec", "loop", "click", "undo", "redo", "devPrev",
                                    "devNext", "bankPrev", "bankNext", "tbPrev", "tbNext", "play", "stop", "rec"};
}  // namespace

std::vector<std::pair<std::string, std::string>> playLayouts(PlayFrom from) {
  if (from == PlayFrom::Keypad) return {{"keys", "As Keyboard"}, {"pads", "Drum Pads"}, {"control", "Transport and Tracks"}};
  return {{"pads", "Drum Pads"}, {"control", "Transport and Tracks"}, {"off", "Off"}};
}

std::string playAction(PlayFrom from, const std::string& layout, int b) {
  if (b < 0) return "";
  if (from == PlayFrom::Fingers) return b < 16 ? pad(b) : "";
  if (layout != "pads" && layout != "control") return "";
  if (from == PlayFrom::Keypad) {
    if (b >= kKeypadButtons) return "";
    if (b >= 20) return std::string("cmd:") + (b == 20 ? "devPrev" : b == 21 ? "devNext" : b == 22 ? "trkPrev" : "trkNext");
    if (b == 19) return "cmd:loop";
    if (layout == "control") return b < 16 ? std::string("cmd:") + kControl[b] : "";
    // pads: four keys of each row, the lowest row first; the fifth key of the upper rows is the transport
    if (b >= 15) return pad(b - 15);
    const int row = b / 5, col = b % 5;
    if (col == 4) return std::string("cmd:") + (row == 0 ? "play" : row == 1 ? "stop" : "rec");
    return pad((3 - row) * 4 + col);
  }
  if (b >= kPadButtons) return "";
  if (b == 14) return "cmd:play";
  if (b == 15) return "cmd:rec";
  if (layout == "control") {
    static const char* c[] = {"play", "stop", "rec", "loop", "devPrev", "devNext", "bankPrev", "bankNext",
                              "tbPrev", "tbNext", "trkPrev", "trkNext", "undo", "click"};
    return std::string("cmd:") + c[b];
  }
  return pad(b);
}

std::string Playable::layout(PlayFrom from) const {
  const auto all = playLayouts(from);
  frame::Prefs* p = fApp.controllers() ? fApp.controllers()->hub().prefs() : nullptr;
  const std::string kept = p ? p->get(prefOf(from)).s : "";
  for (auto& [id, name] : all)
    if (id == kept) return id;
  return all.front().first;
}

void Playable::setLayout(PlayFrom from, const std::string& id) {
  if (from == PlayFrom::Fingers) {
    fFingers = id == "pads";
  } else if (fApp.controllers() && fApp.controllers()->hub().prefs()) {
    fApp.controllers()->hub().prefs()->set(prefOf(from), id);
  }
  release();
  apply();
}

void Playable::apply() {
  Host& h = fApp.host();
  const bool own = layout(PlayFrom::Keypad) != "keys";
  for (const MouseDevice& d : h.keyboards())
    if (isKeypad(d) && h.canOwnKeypad(d)) h.ownKeypad(d, own);
  h.watchPads(layout(PlayFrom::GamePad) != "off");
  h.watchFingers(fFingers);
}

void Playable::act(int id, const std::string& action, bool down, float vel) {
  ui::KeyPiano* k = fApp.keyPiano();
  if (!down) {
    if (fHeld.erase(id) && k) k->release(id);
    return;
  }
  if (action.rfind("pad:", 0) == 0) {
    if (!k || fHeld.count(id)) return;
    const int n = std::atoi(action.c_str() + 4);
    fHeld[id] = n;
    k->press(id, 36 + n, std::clamp(vel, 0.05f, 1.f), false);
  } else if (action.rfind("cmd:", 0) == 0 && fApp.controllers()) {
    fApp.controllers()->hub().follow().command(action.substr(4));
  }
}

void Playable::button(PlayFrom from, int code, bool down, float vel) {
  // ids of their own, far from the computer keys' and the mouse's
  act(70000 + (int)from * 100 + code, down ? playAction(from, layout(from), code) : "", down, vel);
}

void Playable::finger(int finger, float x, float y, bool down) {
  if (down && !fFingers) return;
  const int col = std::clamp((int)(x * 4), 0, 3), row = std::clamp((int)(y * 4), 0, 3);
  act(70200 + finger, down ? pad(row * 4 + col) : "", down, 0.8f);
}

void Playable::release() {
  while (!fHeld.empty()) act(fHeld.begin()->first, "", false, 0);
}

std::vector<int> Playable::held() const {
  std::vector<int> v;
  for (auto& [id, n] : fHeld) v.push_back(n);
  return v;
}

}  // namespace fn::ctl
