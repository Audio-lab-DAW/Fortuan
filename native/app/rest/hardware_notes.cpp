// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the notes of the instrument Outboard (native/instruments/outbi.cpp) to the synths on the desk. The engine stamps each
// with the moment it leaves; a thread here hands it to its MIDI output a little before when that output keeps the time itself
// (MidiSystem::sendAt), and waits for the moment otherwise. It runs only while such an instrument
// stands in the song.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "ctl/controllers.h"
#include "ctl/hub.h"
#include "ctl/midi.h"
#include "devices/dock.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "song/engine.h"

namespace fn::rest {
namespace {
struct Out { std::function<void(const unsigned char*, int)> send; std::function<bool(const unsigned char*, int, int64_t)> early = nullptr; };
using Ports = std::map<std::string, Out>;
int64_t nowNs() { return (int64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct NoteSender {
  std::atomic<bool> run{false};
  std::thread th;
  std::mutex m;
  std::shared_ptr<const Ports> ports = std::make_shared<Ports>();
  void set(Ports p) { std::lock_guard<std::mutex> g(m); ports = std::make_shared<const Ports>(std::move(p)); }
  void start(song::Engine* eng) {
    if (run) return;
    run = true;
    th = std::thread([this, eng] {
      std::vector<song::Engine::HardwareNote> wait;
      while (run) {
        if (eng->hardwareDrain(wait)) std::stable_sort(wait.begin(), wait.end(), [](const auto& a, const auto& b) { return a.ns < b.ns; });
        if (!wait.empty()) {
          std::shared_ptr<const Ports> ps;
          { std::lock_guard<std::mutex> g(m); ps = ports; }
          const int64_t now = nowNs();
          // in order for each output, so a note never passes the one before it
          std::vector<std::string> behind;
          std::erase_if(wait, [&](const song::Engine::HardwareNote& n) {
            if (std::find(behind.begin(), behind.end(), n.port) != behind.end()) return false;
            const bool due = n.ns <= now + 200000 || n.ns >= now + 2000000000LL;  // (a time further away is a broken stamp: at once)
            const auto it = ps->find(n.port);
            const int len = (n.b[0] & 0xe0) == 0xc0 ? 2 : 3;  // program and pressure are two bytes long
            if (it == ps->end()) return due;
            if (n.ns > now && n.ns < now + 20000000LL && it->second.early && it->second.early(n.b, len, n.ns)) return true;
            if (!due) { behind.push_back(n.port); return false; }
            it->second.send(n.b, len);
            return true;
          });
        }
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
    });
  }
  void stop() { if (!run) return; run = false; if (th.joinable()) th.join(); }
  ~NoteSender() { stop(); }
};
NoteSender& notes() { static NoteSender s; return s; }

ctl::MidiSystem* midiOf(AppCore& app) { auto* c = app.controllers(); return c ? c->hub().midi() : nullptr; }

std::vector<std::string> wanted(AppCore& app) {  // the outputs the song's instruments play on
  std::vector<std::string> v;
  const song::Song* S = songOf(app);
  if (!S) return v;
  const fm::Value T = S->value().get("tracks");
  for (size_t i = 0; i < T.size(); ++i) {
    const fm::Value I = T.at(i).get("inst"), p = I.get("port");
    if (I.get("preset").str() == "outbi" && p.isStr() && !p.str().empty() && p.str() != "off") v.push_back(std::string(p.str()));
  }
  return v;
}

class NotePump : public ui::View {  // owns the thread's life, and looks once a second whether an output came or went
 public:
  explicit NotePump(AppCore& app) : fApp(app) { width(0).height(0); setHidden(true); }
  ~NotePump() override;
  void look() {
    ui::ArrangeScreen* A = fApp.arrangement();
    const std::vector<std::string> names = A ? wanted(fApp) : std::vector<std::string>();
    if (names.empty()) { notes().stop(); fSeen.clear(); return; }
    std::vector<std::string> seen;
    Ports use;
    ctl::MidiSystem* M = midiOf(fApp);
    if (M) for (auto& p : M->ports()) {
      if (p.input || use.count(p.name) || std::find(names.begin(), names.end(), p.name) == names.end()) continue;
      seen.push_back(p.id);
      if (!M->open(p.id)) continue;
      use[p.name] = {[M, id = p.id](const unsigned char* b, int n) { M->send(id, b, (size_t)n); },
                     [M, id = p.id](const unsigned char* b, int n, int64_t at) { return M->sendAt(id, b, (size_t)n, at); }};
    }
    for (auto& sp : syncPorts()) if (sp.send) use[sp.name] = {[send = sp.send](const unsigned char* b, int n) { send(b, n, 0); }};  // tests
    if (seen != fSeen || !notes().run) { fSeen = seen; notes().set(std::move(use)); }
    notes().start(&A->engine());
    wakeAt(fNow + 1);
  }
  void wake(double now) override { fNow = now; look(); }
  bool hitSelf(SkPoint) const override { return false; }
 private:
  AppCore& fApp;
  std::vector<std::string> fSeen;
  double fNow = 0;
};
NotePump* gPump = nullptr;
NotePump::~NotePump() { if (gPump == this) gPump = nullptr; notes().stop(); }
}  // namespace

void installHardwareNotes(AppCore& app) {
  AppCore* ap = &app;
  if (auto* D = app.devicesDock()) D->midiOuts = [ap] {
    std::vector<std::string> v;
    if (auto* M = midiOf(*ap)) for (auto& p : M->ports()) if (!p.input && std::find(v.begin(), v.end(), p.name) == v.end()) v.push_back(p.name);
    for (auto& sp : syncPorts()) if (sp.send) v.push_back(sp.name);
    return v;
  };
  if (!app.arrangement()) return;
  auto before = app.arrangement()->onSongChanged;
  app.arrangement()->onSongChanged = [ap, before] {
    if (before) before();
    if (!gPump && wanted(*ap).empty()) return;
    if (!gPump || gPump->window() != &ap->ui()) gPump = ap->ui().root()->add<NotePump>(*ap);
    gPump->look();
  };
}
}  // namespace fn::rest
