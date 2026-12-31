// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the computer's keys as an instrument, without the app's thread. The app says ahead of time which note every key
// plays (plays); a thread that only reads the keyboard sounds them (key), however busy the picture is. The app gets the same
// keys from the window as before: it records and shows them, and sounds the ones that did not come this way (took).
// The readers: platform/win/quick_keys_win.cpp (raw input), platform/linux/quick_keys_linux.cpp (Fortuan OS, from the kernel),
// platform/mac/quick_keys_mac.mm (Game Controller). Without one everything goes by the app's thread.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

#include "ctl/direct.h"

namespace fn::ui {

class QuickKeys {
 public:
  static constexpr int kPlaces = 49;  // kp::kKeys and 0
  using Said = std::shared_ptr<const ctl::MidiSounded>;
  // the app's thread. No tracks: the keys mean something else now, or the window is not in front
  void plays(ctl::DirectRoute r, song::LiveSink sink);
  Said took(int place, bool down);  // the window's key arrived: what it sounded already, or null
  // the reader's thread
  void key(int place, bool down);
  void mod(int bit, bool down);     // Shift, Ctrl, Alt, Cmd and Windows: with one of them a key is a shortcut
  std::atomic<uint32_t> first{0}, late{0};  // presses that came this way first, and after the window's

  static int placeOfScan(int code);  // a PC's scan code; Linux numbers its keys the same way
  static int placeOfHid(int usage);  // a USB keyboard's own number

 private:
  std::mutex fM;
  ctl::DirectNotes fNotes;
  bool fPlays = false, fDown[kPlaces] = {};
  int fMods = 0;
  Said fOn[kPlaces], fOff[kPlaces];  // sounded, the window's key still to come
  int64_t fApp[kPlaces] = {};        // the window's key came first (when)
};
QuickKeys& quickKeys();

}  // namespace fn::ui
