// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what Catch plays beyond its own track. Its instrument track is played inside 421Thalamus (note_send.h); here
// the same notes go to a picked MIDI output (a thread, every millisecond) and to Record and Capture of the track it plays.
// Nothing runs while no Catch in the song has "Plays" or "MIDI out" set.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "../../engine/core/note_send.h"
#include "../../instruments/catch_tell.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/view.h"
#include "ctl/controllers.h"
#include "ctl/hub.h"
#include "ctl/midi.h"
#include "midiwin/midiwin.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "scene.h"
#include "song/engine.h"
#include "song/song.h"

namespace fn::rest {
namespace {

using Clock = std::chrono::steady_clock;
using Send = std::function<void(const unsigned char*, int)>;
struct Note { al::catchn::Told e; Clock::time_point at; };

struct Out {
  std::atomic<bool> run{false};
  std::thread th;
  std::mutex m;                                                  // ports, held, forUi
  std::map<std::string, Send> ports;                             // by name, those a Catch sends to
  std::set<std::tuple<uint32_t, std::string, int>> held;         // device, port, key
  std::vector<Note> forUi;
  void send(const Send& to, int a, int b, int c) { const unsigned char x[3] = {(unsigned char)a, (unsigned char)b, (unsigned char)c}; to(x, 3); }
  void take() {
    std::lock_guard<std::mutex> l(m);  // taken and sent in one go: the thread and catchPump() must not pass each other
    takeLocked();
  }
  void takeLocked() {
    std::vector<al::catchn::Told> in;
    al::catchn::told(in);
    const bool lost = al::catchn::lost();
    const auto now = Clock::now();
    for (const auto& e : in) {
      if (e.to[0] && forUi.size() < 4096) forUi.push_back({e, now});
      const auto it = ports.find(e.port);
      if (it == ports.end()) continue;
      if (e.kind == al::NoteSend::On) {
        send(it->second, 0x90, e.pitch, std::clamp((int)std::lround(e.v * 127), 1, 127));
        held.insert({e.serial, it->first, e.pitch});
      } else if (e.kind == al::NoteSend::Off) {
        if (held.erase({e.serial, it->first, e.pitch})) send(it->second, 0x80, e.pitch, 0);
      } else {
        const int b = std::clamp(8192 + (int)std::lround(e.v / 2 * 8191), 0, 16383);  // the usual range: two semitones
        send(it->second, 0xE0, b & 127, b >> 7);
      }
    }
    if (lost) letGoLocked();  // an end may be among what was lost
  }
  void letGoLocked() {
    for (auto& [serial, port, key] : held)
      if (auto it = ports.find(port); it != ports.end()) send(it->second, 0x80, key, 0);
    held.clear();
  }
  // ends what sounds out there, then takes the new ports, with no note able to start in between
  void change(std::map<std::string, Send> use) {
    std::lock_guard<std::mutex> l(m);
    takeLocked();  // what was told so far belongs to the old ports
    letGoLocked();
    for (auto& [name, to] : ports) send(to, 0xE0, 0, 64);
    ports = std::move(use);
  }
  void start() {
    if (run) return;
    run = true;
    th = std::thread([this] {
      while (run) { take(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    });
  }
  void stop() { if (run) { run = false; if (th.joinable()) th.join(); } change({}); }  // no port is kept: the MIDI system may go next
  ~Out() { run = false; if (th.joinable()) th.join(); }
};
Out& out() { static Out o; return o; }

AppCore* gApp = nullptr;
std::string gSet;  // which devices send where; "" = none

ctl::MidiSystem* midiOf(AppCore& app) {
  auto* c = app.controllers();
  return c ? c->hub().midi() : nullptr;
}

// the notes into Record and Capture, about 30 times a second while a Catch sends
class Pump : public ui::View {
 public:
  Pump() { width(0).height(0); setHidden(true); }
  ~Pump() override;
  bool hitSelf(SkPoint) const override { return false; }
  void wake(double now) override {
    if (gSet.empty()) return;
    catchPump();
    wakeAt(now + 0.033);
  }
};
Pump* gPump = nullptr;
Pump::~Pump() { if (gPump == this) { gPump = nullptr; out().stop(); gSet.clear(); gApp = nullptr; } }

}  // namespace

std::vector<std::string> midiOutNames() {
  std::vector<std::string> r;
  if (gApp)
    if (auto* m = midiOf(*gApp))
      for (auto& p : m->ports())
        if (!p.input && std::find(r.begin(), r.end(), p.name) == r.end()) r.push_back(p.name);
  for (auto& sp : syncPorts())
    if (sp.send && std::find(r.begin(), r.end(), sp.name) == r.end()) r.push_back(sp.name);
  return r;
}

void catchPump() {
  out().take();
  std::vector<Note> got;
  { std::lock_guard<std::mutex> l(out().m); got.swap(out().forUi); }
  ui::ArrangeScreen* A = gApp ? gApp->arrangement() : nullptr;
  auto& tap = midiwin::hub().onNote;
  if (!A || !tap) return;
  const auto now = Clock::now();
  for (const Note& n : got) {
    if (n.e.kind == al::NoteSend::Bend) continue;
    const bool on = n.e.kind == al::NoteSend::On;
    int pass = 0;
    const double beat = A->engine().heardBeat(std::chrono::duration<double>(now - n.at).count(), &pass);
    if (on && !std::isfinite(beat)) continue;
    tap(n.e.to, n.e.pitch, on ? n.e.v : 0.f, on, beat, pass);
  }
}

void catchSong() {
  if (!gApp) return;
  ui::ArrangeScreen* A = gApp->arrangement();
  const song::Song* s = A ? A->song() : nullptr;
  std::string set;
  std::set<std::string> ports;
  for (int i = 0; s && i < (int)s->tracks.size(); ++i) {
    const fm::Value t = s->trackValue(i), F = t.get("fx");
    for (size_t k = 0; k < F.size(); ++k) {
      const fm::Value f = F.at(k), p = f.get("p");
      if (f.get("type").str() != "catch" || !fm::scene::fxInScene(f, fm::scene::truthy(t.get("fxByp"))) || !p.isObj()) continue;
      const std::string to(p.get("playT").str()), mo(p.get("mo").str());
      if (to.empty() && mo.empty()) continue;
      set += s->tracks[(size_t)i].id + "|" + std::to_string(k) + "|" + to + "|" + mo + "\n";
      if (!mo.empty()) ports.insert(mo);
    }
  }
  if (set == gSet) return;
  gSet = set;
  Out& o = out();
  std::map<std::string, Send> use;
  if (auto* M = midiOf(*gApp))
    for (auto& p : M->ports())
      if (!p.input && ports.count(p.name) && M->open(p.id)) {
        const std::string id = p.id;
        use[p.name] = [M, id](const unsigned char* b, int n) { M->send(id, b, (size_t)n); };
      }
  for (auto& sp : syncPorts())
    if (sp.send && ports.count(sp.name)) use[sp.name] = [send = sp.send](const unsigned char* b, int n) { send(b, n, 0); };
  o.change(std::move(use));
  if (set.empty()) { o.stop(); return; }
  o.start();
  if (!gPump || gPump->window() != &gApp->ui()) gPump = gApp->ui().root()->add<Pump>();
  gPump->wakeAt(0);
}

void installCatchOut(AppCore& app) { gApp = &app; }
void catchShutdown() { out().stop(); gSet.clear(); gApp = nullptr; }

}  // namespace fn::rest
