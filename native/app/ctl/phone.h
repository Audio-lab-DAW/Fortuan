// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a phone or a tablet as a controller (Ilja's pick PH3 MO2 PR1 FO1, 28 Dec 2026). The phone opens a page that
// Fortuan itself gives (res/phone/page.html, over ctl/phone_net.h); nothing is installed on it. Pages: the selected device's knobs,
// its window as a picture that can be touched, keys or pads, the mixer. It makes no sound itself.
// It has the same rule as OSC: off until it is turned on, and a phone does nothing before the user allowed it here. A phone is known
// by a secret it was given, not by its address. It uses the addresses of ctl/osc_remote.h; there is none that opens, saves or
// deletes anything.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctl/osc.h"
#include "ctl/phone_net.h"

namespace fn::frame { class Prefs; struct Json; }

namespace fn::ctl {

class Hub;
class OscRemote;

class Phone {
 public:
  Phone(Hub& hub, OscRemote& osc, frame::Prefs& prefs, std::function<void()> wake);
  ~Phone();
  static void define(frame::Prefs& p);

  void start();                       // at the start of the app: on when it was on
  void setOn(bool on);                // remembered
  bool on() const { return fPort.isOpen(); }
  const std::string& error() const { return fError; }
  int port() const;
  void setPort(int p);
  std::string address() const;        // "http://192.168.1.20:4210", "" = no network
  std::string cableAddress() const;   // the same page for a phone whose cable is a way in (the window says how)

  enum class Is { Asks, Allowed, Always, Blocked };
  struct Dev { std::string name, code; Is is = Is::Asks; int here = 0; uint32_t from = 0; };  // code: the four digits both screens show
  const std::map<std::string, Dev>& devices() const { return fDevs; }  // by the secret
  void set(const std::string& id, Is s);
  void forget(const std::string& id);
  bool any() const;                   // an allowed one is connected
  std::function<void(const std::string& id)> onAsk;
  std::function<void()> onChanged;

  // the device window: a picture at most `most` pixels wide (a JPEG; "" = nothing is open), and a finger on it, 0..1
  struct Shot { std::string jpeg, name; int w = 0, h = 0; };
  std::function<Shot(int most)> shoot;
  std::function<void(int kind, float x, float y, float dy)> touch;  // 0 down, 1 move, 2 up, 3 scroll

  // the computer's mouse on the phone: moved by dx, dy; button 1 down, 0 up, -1 neither. False = no phone shows it
  // edge: the phone's side it comes in by, 0 left, 1 right (it goes out there again); at: how far down, 0..1
  bool mouse(double dx, double dy, int button, int edge = -1, double at = .5);
  void mouseWheel(double dy);
  void mouseOff();
  std::function<void()> onMouseBack;  // it went out at the phone's left side

  void pump();                        // what came in (UI thread)
  void tick();                        // a wake came due
  double nextDue() const { return fDue; }
  std::function<void(double due)> wakeAt;

 private:
  struct Con {
    std::string dev;                  // "" = has not said hello
    std::map<std::string, osc::Arg> sent;
    std::map<std::string, double> hold;
    std::map<std::string, std::string> held;  // address -> the parameter a finger is on
    std::map<int, std::pair<int, int>> keys;  // finger -> track, pitch
    bool all = true, window = false, wantShot = false;
    int wide = 900;
    size_t shot = 0;                  // of the last picture
  };
  bool allowed(const Con& c) const;
  void text(int id, Con& c, const std::string& s);
  void hello(int id, Con& c, const frame::Json& j);
  void letGo(Con& c);
  void tell(int id, const frame::Json& j);
  void picture(int id, Con& c);
  void keep();
  void changed() { if (onChanged) onChanged(); }
  void soon();
  void ask(double due);
  void state(std::vector<osc::Msg>& r);

  Hub& fHub;
  OscRemote& fOsc;
  frame::Prefs& fPrefs;
  std::function<void()> fWake;
  web::Port fPort;
  std::string fError;
  std::map<std::string, Dev> fDevs;
  std::map<int, Con> fCons;
  double fDue = -1, fAt = -1, fShotAt = -1, fShotGap = 1. / 12;  // a picture that takes long to make comes less often
  bool fStale = true;
  int fMouse = 0;                     // the connection the mouse is on
};

}  // namespace fn::ctl
