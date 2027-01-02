// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS, Settings > System > Wireless: Wi-Fi networks and Bluetooth devices, and the locked screen. The work is done by
// fortuan-system/radio (root) and fortuan-lock; what they answer is kept here and shown by the page.
// Nothing here looks for anything by itself: only the open page asks, and Live switches an unused Bluetooth off.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "frame/json.h"

namespace fn::ui { class View; }
namespace fn::os {

class System;

class Radio {
 public:
  explicit Radio(System& s);
  ~Radio();
  const frame::Json& state() const { return fState; }  // {"wifi": {...}, "bt": {...}}; Null = not asked yet
  const std::string& says() const { return fSays; }    // what is going on, or went wrong
  const std::string& code() const { return fCode; }    // to type on the keyboard that is being paired
  bool busy() const { return fBusy > 0; }
  // args as in the tool's own list; what: shown until it has answered
  void ask(std::vector<std::string> args, const std::string& what = "");
  void join(const std::string& name, const std::string& password);
  void stage(bool on);                  // Live began or ended
  std::map<const void*, std::function<void()>> onChange;

  // the lock
  bool locks() const;                   // a password was chosen
  void lock();
  void newPassword();
  void forgetPassword();

 private:
  void told();
  void lockTool(std::vector<std::string> args, const std::string& done);
  System& fSys;
  frame::Json fState;
  std::string fSays, fCode;
  int fBusy = 0;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};

void addRadioPage(ui::View* page, Radio& r);

}  // namespace fn::os
