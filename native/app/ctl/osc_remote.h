// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Fortuan on OSC. A phone, a tablet or another program on the same network plays, mixes and turns the selected
// device's knobs, and gets every change back; lights and visuals get the beat, the sections and the levels. Off until the user turns
// it on. A device is heard only once the user allowed it, and there is no message that opens, saves, deletes or closes anything.
// The addresses: docs/native-ui/osc.md, help() below. They use the same targets as templates and mixing surfaces (ctl/follow.h).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctl/osc.h"

namespace fn::frame { class Prefs; }

namespace fn::ctl {

class Hub;
struct CTrack;

class OscRemote {
 public:
  // clock = the hub's. wake: from any thread, so that pump() is called soon
  OscRemote(Hub& hub, frame::Prefs& prefs, std::function<void()> wake);
  ~OscRemote();
  static void define(frame::Prefs& p);

  void start();                       // at the start of the app: on when it was on (error() when the port is taken)
  void setOn(bool on);                // remembered
  bool on() const { return fPort.isOpen(); }
  const std::string& error() const { return fError; }
  int port() const;
  int answers() const;                // the port that phones listen on
  void setPort(int p);
  void setAnswers(int p);
  std::string sendTo() const;         // lights and visuals, as typed: "192.168.1.30:7000, ..."
  std::string setSendTo(const std::string& text);  // "" = fine, else what is wrong with it

  enum class Is { Asks, Allowed, Always, Blocked };
  const std::map<uint32_t, Is>& devices() const { return fDevs; }
  void set(uint32_t ip, Is s);
  void forget(uint32_t ip);
  std::function<void(uint32_t ip)> onAsk;  // a device nobody decided about yet
  std::function<void()> onChanged;

  void pump();                        // the network's messages (UI thread)
  void tick();                        // a wake came due
  double nextDue() const { return fDue; }
  std::function<void(double due)> wakeAt;

  // one message, as if from an allowed device; false = Fortuan has no such address
  bool apply(const osc::Msg& m, uint32_t from = 0);
  // the same from a phone's page, which keeps its own list of what a finger holds: address -> parameter
  bool applyFor(const osc::Msg& m, std::map<std::string, std::string>& held);
  static const std::vector<std::pair<std::string, std::string>>& help();  // address, what it does

 private:
  friend class Phone;                 // says the same things to its page
  std::string idOf(const std::string& address);  // the parameter of a fader or knob, "" = none
  struct Out {                        // one that gets the changes
    uint32_t ip = 0;
    int port = 0;
    std::map<std::string, osc::Arg> sent;
    std::map<std::string, double> hold;  // moved there just now: not sent back before this time
    std::set<std::string> again;         // sent since: comes once more, a network may lose a message
    double againAt = -1;
  };
  void changed() { if (onChanged) onChanged(); }
  void listen();
  void outs();                        // who gets the changes
  void soon();
  void ask(double due);
  void moment(std::vector<osc::Msg>& r, int tracks);  // where the song is, and the levels
  void rest(std::vector<osc::Msg>& r, int tracks);    // transport, master, the 8 knobs
  void strip(std::vector<osc::Msg>& r, const std::vector<CTrack>& ts, const std::vector<std::pair<std::string, std::string>>& returns, int i, bool selected);
  void letGo(uint32_t from);
  void sayAgain(Out& o, double t);
  bool toTrack(const std::string& rest, const osc::Msg& m, uint32_t from);
  bool turn(const std::string& id, double v);

  Hub& fHub;
  frame::Prefs& fPrefs;
  std::function<void()> fWake;
  osc::Port fPort;
  std::string fError;
  std::map<uint32_t, Is> fDevs;
  std::vector<Out> fOuts;
  std::map<std::string, std::pair<uint32_t, std::string>> fHeld;  // "/track/1/volume" -> who holds it, the parameter
  double fDue = -1, fAt = -1, fAllAt = -1;
  bool fStale = true;
  int fCount = 0, fLeft = 0, fNext = 0;  // tracks; of this round still to read; where it goes on
};

}  // namespace fn::ctl
