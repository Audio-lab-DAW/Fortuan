// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the user's hands are on (Ilja, 31 Dec 2026: "everything should be tailored to this setup of the
// user. What keyboard do they have? What mouse do they have? It should all be automatic"). A mouse or only a trackpad,
// which buttons the mouse has beside left, right and wheel, and what each is called. Looked at when the app starts, comes
// back to the front, or shows the mouse; kept in between, so that any text can ask for it while drawing.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "platform/platform.h"

namespace fn::mice {
struct Model;
}

namespace fn::frame {
class Prefs;
}

namespace fn::hands {

struct Hands {
  bool mouse = false, pad = false;   // both false: the computer does not say (tests, the browser build)
  int extra = 0;                     // buttons of the mouse beside left, right and the wheel; -1: a mouse nobody knows
  const mice::Model* model = nullptr;  // the picture of the mouse, or of the trackpad where there is no mouse
  std::vector<int> at;               // the picture's extra buttons (for lighting them)
  std::string name;                  // "Logitech MX Master 3 and 3S"; empty without a mouse
  std::map<int, std::string> names;  // by PointerEvent::button, from 3 on: "Back button", "Side button 4"
  bool told() const { return mouse || pad; }
  bool padOnly() const { return pad && !mouse; }  // a laptop, or a desk with a trackpad alone
  bool operator==(const Hands&) const = default;
};

Hands handsOf(Host& host, const frame::Prefs& p);
const Hands& current();
bool refresh(Host& host, const frame::Prefs& p);  // look again; true = something changed
void set(Hands h);                                // tests
std::string buttonName(int button);               // of this user's mouse; empty = no name of its own

}  // namespace fn::hands
