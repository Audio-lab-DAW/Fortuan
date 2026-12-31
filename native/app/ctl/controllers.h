// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 12): the controllers in the app. Owns the hub (on the platform's MIDI), ties its wakes to
// the window's frame clock, registers the commands (MIDI learn, stop all controllers, Controllers window, Push window,
// pad pressure) and keeps the Push in step with Settings. AppCore makes one; the song layer gives the ctl::Model.
#pragma once
#include <functional>
#include <memory>

#include "ctl/hub.h"
#include "ctl/osc_remote.h"
#include "ctl/phone.h"

namespace fn::frame { class AppFrame; }
namespace fn::ui { class Window; class View; }

namespace fn::ctl {

class Controllers {
 public:
  // midi = makePlatformMidi() in the apps, a VirtualMidi in tests, nullptr = none
  // wake: from any thread, so that osc().pump() is called soon
  Controllers(frame::AppFrame& fr, ui::Window& w, Model& model, std::unique_ptr<MidiSystem> midi, std::function<void()> wake = {});
  ~Controllers();
  Hub& hub() { return *fHub; }
  OscRemote& osc() { return *fOsc; }  // phones, tablets, lights and visuals (its window: rest/osc_window.cpp)
  std::function<void()> onOsc;        // its devices or its switch changed
  Phone& phone() { return *fPhone; }  // a phone's own page (its window: rest/phone_window.cpp)
  std::function<void()> onPhone;      // its devices or its switch changed
  ui::Window& window() { return fWin; }
  ui::View* openWindow();      // the Controllers window (devices on/off, mappings)
  class PushView* openPush();  // the Push window
  std::function<void(std::function<void(std::vector<std::string>)>)> openFiles;  // the computer's own file window
  std::function<void(ui::View*)> addConnected;  // puts the list of what is connected (ctl/connected.h: it needs the whole app)
  std::function<std::unique_ptr<ui::View>()> livePage;  // its page Live setup (core/live_setup.cpp makes it: it needs the whole app)
  void syncPushList();         // the Presets window opens, follows and closes with the list on the Push
  ui::View* openPushEditor(const std::string& control = "");  // what the Push's buttons do and how they light
  frame::AppFrame& frame() { return fFr; }
  std::function<bool()> padsShown;  // the keyboard piano is open and shows the Push itself: no second window by itself

 private:
  class Clock;
  frame::AppFrame& fFr;
  ui::Window& fWin;
  std::unique_ptr<Clock> fClock;
  std::unique_ptr<Hub> fHub;
  class OscClock;
  std::unique_ptr<OscClock> fOscClock;
  std::unique_ptr<OscRemote> fOsc;
  std::set<uint32_t> fOscNotes;  // devices whose question is on the screen
  class PhoneClock;
  std::unique_ptr<PhoneClock> fPhoneClock;
  std::unique_ptr<Phone> fPhone;
  std::set<std::string> fPhoneNotes;
  int fObs = 0;
  bool fHadPush = false;
};

}  // namespace fn::ctl
