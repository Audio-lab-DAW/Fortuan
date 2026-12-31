// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS, Settings > System: the trackpad, mice, the keyboard, and what the system's own switches do. Ilja's pick, 27 Dec
// 2026; docs/native-ui/own-system-settings.md. Prefs ("sys.") are the truth. What a finger should feel at once goes into a file
// in memory that X reads itself (input_shared.h); the rest goes to fortuan-system/settings, which keeps it in data/settings.env.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "os/input_shared.h"

namespace fn { class AppCore; }
namespace fn::ui { class View; }
namespace fn::frame { class Prefs; }
namespace fn::os {

class System;
class Radio;

class Input {
 public:
  explicit Input(System& s);
  ~Input();
  void look();                        // UI thread, after every round of the main loop: Live began or ended, a text field got the keys
  void scale(float pixels);           // UI thread: pixels for a point, for macOS's own speeds
  const FnInput* told() const { return fMap; }  // the file itself: X writes there when fingers are lifted; null = there is none
  FnInput now() const;                // what X has been told (tests, the page's picture)
  std::string doubledText() const;    // "E 14, T 3", the worst first
  void forgetDoubled();
  Radio& radio();

 private:
  void changed(const std::string& id);
  void readSystem();
  void write();                       // the prefs into the file X reads
  void keepSoon();
  void pointerSoon();
  void say(const std::string& key, const std::string& value);  // one line of settings.env, by the system's own tool
  std::string livePick() const;
  System& fSys;
  frame::Prefs& fP;
  FnInput* fMap = nullptr;
  int fObs = 0;
  bool fLive = false, fTyping = false;
  std::shared_ptr<int> fKeep = std::make_shared<int>(0);  // the newest request to keep the file; gone with this object
  std::shared_ptr<int> fLook = std::make_shared<int>(0);  // the newest look of the pointer
  std::shared_ptr<bool> fRepeat = std::make_shared<bool>(false);  // xset has to hear of it
};

uint32_t accelOf(const std::string& id);   // "mac" → FN_ACCEL_MAC; "off" for anything else
void addInputPage(ui::View* page, frame::Prefs& p, Input& in);  // the curve under Settings > System > Pointer
void fillInputLists();                     // every keyboard and every place the system knows, as choices
std::string keyName(int kernelKey);        // "E", "Space"; "" = a key without a name here

}  // namespace fn::os
