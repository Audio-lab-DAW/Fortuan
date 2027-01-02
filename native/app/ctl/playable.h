// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: playing with what is not a MIDI controller (Ilja, 30 Dec 2026): a gaming keypad with buttons of its own,
// a game controller, and fingers on the trackpad. The platform says what was pressed; here it becomes a drum pad of the
// selected track or a command. docs/native-ui/controllers.md
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fn { class AppCore; }

namespace fn::ctl {

enum class PlayFrom { Keypad, GamePad, Fingers };

// The keypad's buttons, 0..23: keys 01 to 19 row by row, 20 (under the thumb), then up, down, left, right.
// The game controller's, 0..15: A B X Y, L1 R1 L2 R2, up down left right, L3 R3, Menu, Options.
constexpr int kKeypadButtons = 24, kPadButtons = 16;

// what a button does in a layout: "pad:0".."pad:15", "cmd:play"..., "" = nothing
std::string playAction(PlayFrom from, const std::string& layout, int button);
// the ready layouts, id and shown name; the first one is what a device starts with
std::vector<std::pair<std::string, std::string>> playLayouts(PlayFrom from);

class Playable {
 public:
  explicit Playable(AppCore& app) : fApp(app) {}
  std::string layout(PlayFrom from) const;
  void setLayout(PlayFrom from, const std::string& id);
  void button(PlayFrom from, int code, bool down, float vel);
  void finger(int finger, float x, float y, bool down);  // x, y 0..1 from the trackpad's left and bottom
  bool fingers() const { return fFingers; }
  void apply();               // tells the platform what to read, and remaps the keypads
  void release();             // every held note ends
  std::vector<int> held() const;  // the pads that sound (tests)

 private:
  void act(int id, const std::string& action, bool down, float vel);
  AppCore& fApp;
  bool fFingers = false;      // for this run only: a touch must never make sound by surprise
  std::map<int, int> fHeld;   // press id -> pad
};

}  // namespace fn::ctl
