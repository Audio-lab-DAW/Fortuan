// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a phone as microphone for room correction (Ilja, 27 Dec 2026: "use your phone as the microphone", "a QR code
// appears, and then it goes to the web app"). The code on screen opens a page (phone/public); the page listens and sends what it
// hears, locked (phone_lock.h), over a small server that can't read it (phone/src/worker.js). Nothing to install, no account.
// Two threads of its own that only wait for the network; what comes in is handed to the UI thread in pump().
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/phone_lock.h"

namespace fn {
namespace frame { struct Json; }

class PhoneMic {
 public:
  static std::string server;              // tests put their own here
  static bool possible();                 // this build has a network
  // wake: from any thread, so that pump() is called soon
  explicit PhoneMic(std::function<void()> wake);
  ~PhoneMic();                            // the phone is told goodbye
  std::string address() const;            // what the code on screen says
  bool here() const { return fHere; }     // a phone is connected and said hello
  bool lost() const { return fLost; }     // Fortuan can't reach the server
  bool processed() const { return fProcessed; }  // the phone would not give its microphone's sound untouched
  double rate() const { return fRate; }

  std::function<void()> onState;                                     // here() or lost() changed
  std::function<void(const std::string&)> onDo;                      // a button on the phone: "measure", "again", "stop", "apply"
  std::function<void(const std::vector<uint8_t>& pcm)> onHeard;      // more sound of the take that runs: 16 bit, mono
  std::function<void()> onBroken;                                    // a piece of it is missing

  void show(const frame::Json& state);    // what the phone shows (page.js, draw()); sent when it differs
  void progress(double at);               // 0..1
  void record();                          // a new take begins; onHeard follows
  void quit();                            // it is over
  void pump();                            // the UI thread

 private:
  struct Line;
  void tell(const std::string& json);
  std::shared_ptr<Line> fLine;            // the threads hold it too: they may outlive this by one answer of the server
  std::unique_ptr<phone::Lock> fLock;
  bool fHere = false, fLost = false, fProcessed = false;
  double fRate = 48000;
  int fTake = -1, fTold = 0;
  uint32_t fTakes = 0, fNext = 0;
  std::string fShown;
};
}  // namespace fn
