// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "mice/hands.h"

#include <algorithm>
#include <cctype>

#include "frame/settings_mouse.h"
#include "frame/store.h"

namespace fn::hands {
namespace {
Hands& kept() {
  static Hands h;
  return h;
}
std::string lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
bool isPad(const MouseDevice& d) {
  if (const mice::Model* m = mice::modelOf(d)) return std::string(m->id).find("pad") != std::string::npos;
  const std::string n = lower(d.name);
  return n.find("trackpad") != std::string::npos || n.find("touchpad") != std::string::npos || n.find("touch pad") != std::string::npos;
}
// "Back" -> "Back button"; a name that says what it is stays
std::string asButton(const std::string& name) {
  const std::string n = lower(name);
  for (const char* w : {"button", "wheel", "paddle", "joystick", "trigger", "ball", "key", "squeezed"})
    if (n.find(w) != std::string::npos) return name;
  return name + " button";
}
}  // namespace

Hands handsOf(Host& host, const frame::Prefs& p) {
  Hands h;
  for (const MouseDevice& d : host.mice()) {
    const bool pad = isPad(d);
    (pad ? h.pad : h.mouse) = true;
    if (pad && !h.model) h.model = mice::modelOf(d);
  }
  if (!h.mouse) {
    if (h.pad && !h.model) h.model = mice::model("generic-pad");
    return h;
  }
  h.model = nullptr;
  const frame::MouseNow now = frame::mouseNow(host, p);
  if (!now.model || std::string(now.model->id).find("pad") != std::string::npos) return h;
  h.model = now.model;
  h.name = now.name;
  const std::map<int, int> map = frame::readButtonMap(p.text(now.map));
  for (int i = 0; i < (int)now.model->buttons.size(); ++i) {
    const mice::Button& b = now.model->buttons[(size_t)i];
    if (i < 3 || !*b.name) continue;
    ++h.extra;
    h.at.push_back(i);
    const auto own = map.find(i);
    const int code = own != map.end() ? own->second : b.code;
    if (code > 2) h.names.emplace(code, asButton(b.name));
  }
  if (now.unknown) h.extra = -1;  // the plain picture stands in: how many buttons it has is not known
  return h;
}

const Hands& current() { return kept(); }
void set(Hands h) { kept() = std::move(h); }
bool refresh(Host& host, const frame::Prefs& p) {
  Hands h = handsOf(host, p);
  if (h == kept()) return false;
  kept() = std::move(h);
  return true;
}
std::string buttonName(int button) {
  const auto it = kept().names.find(button);
  return it == kept().names.end() ? std::string() : it->second;
}

}  // namespace fn::hands
