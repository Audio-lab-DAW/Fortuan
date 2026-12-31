// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: the questions of the first start (Ilja's pick FS3, 27 Dec 2026): everything that can be found is found and chosen
// already, and it still asks. The keyboard's letters come from what macOS remembers in this Mac's own memory (only read), the
// place from its country, mice, keyboards, controllers and sound cards from the system. Also "Start fresh".
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fn::os {

class System;

struct Guess { std::string layout, zone; };              // "" = it can't tell
Guess guessFrom(const std::string& remembered);          // "fr-BE:6": macOS's language, and its number for the keyboard
std::string rememberedKeyboard();                        // of this Mac; "" = no Mac, or nothing there
struct Gear { std::string name, kind; };                 // kind: Keyboard, Trackpad, Mouse, Sound, Controller
std::vector<Gear> readGear(const std::string& inputs, const std::string& cards, const std::function<bool(int card)>& sounds = nullptr);  // /proc/bus/input/devices, /proc/asound/cards
std::vector<Gear> gear();

class First {
 public:
  explicit First(System& s);
  ~First();
  void look();        // the first start asks once, never in Live
  void open();
  void fresh();       // asks, then every setting is as it came, and the computer restarts

 private:
  System& fSys;
  bool fDue = false;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};

}  // namespace fn::os
