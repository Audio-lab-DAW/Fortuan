// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge, the app's half (docs/native-ui/daw-bridge.md). The engine holds the sound and the place in the song; here the
// output goes to the DAW when one opens the plug-in and back when it leaves, the DAW's tempo goes into the song, Play shows what
// the DAW does, and a MIDI port "Fortuan Bridge" stands for as long as the DAW is there. Nothing polls: the bridge wakes the app.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "ctl/direct.h"
#include "ctl/midi.h"
#include "ctl/ump.h"
#include "rest/daw_install.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "song/engine.h"

namespace fn::rest {
namespace {

constexpr const char* kIn = "in:fortuan-bridge";
constexpr const char* kOut = "out:fortuan-bridge";

// what the sound thread heard, on its way to the app's thread. Never destroyed: that thread may still be in it
struct Heard {
  std::mutex m;
  std::vector<ctl::MidiIn> in;
  std::vector<int64_t> at;
  std::shared_ptr<ctl::DirectNotes> direct;
  Host* host = nullptr;
};
Heard& heard() { static Heard* h = new Heard; return *h; }

void wakeApp(void*) {
  std::lock_guard<std::mutex> g(heard().m);
  if (heard().host) heard().host->wakeFromThread();
}

void hearMidi(void*, const uint8_t* b, int n) {  // on the sound thread: the note sounds in the block it belongs to
  Heard& H = heard();
  std::shared_ptr<ctl::DirectNotes> d;
  { std::lock_guard<std::mutex> g(H.m); d = H.direct; }
  if (!d || n <= 0) return;
  const int64_t at = ctl::midiNowNs();
  auto sounded = d->play(kIn, b, (size_t)n);
  std::lock_guard<std::mutex> g(H.m);
  if (H.in.size() < 4096) { H.in.push_back({std::vector<uint8_t>(b, b + n), {}, {}, std::move(sounded)}); H.at.push_back(at); }
  if (H.host) H.host->wakeFromThread();
}

class DawMidi;
DawMidi* gDaw = nullptr;  // the app's own, one

class DawMidi : public ctl::MidiSystem {
 public:
  DawMidi(std::unique_ptr<ctl::MidiSystem> system, AppCore& app)
      : ctl::MidiSystem(system ? system->direct : std::make_shared<ctl::DirectNotes>()), fSys(std::move(system)), fApp(app) {
    if (fSys) {
      fSys->onMessage = [this](const std::string& id, const uint8_t* b, size_t n) { if (onMessage) onMessage(id, b, n); };
      fSys->onNoteMove = [this](const std::string& id, const ctl::MidiNoteMove& m) { if (onNoteMove) onNoteMove(id, m); };
      fSys->onSync = [this](const std::string& id, const uint8_t* b, size_t n) { if (onSync) onSync(id, b, n); };
      fSys->onPortsChanged = [this] { if (onPortsChanged) onPortsChanged(); };
    }
    gDaw = this;
  }
  ~DawMidi() override {
    if (gDaw == this) gDaw = nullptr;
    std::lock_guard<std::mutex> g(heard().m);
    heard().host = nullptr;
    heard().direct.reset();
  }
  std::string name() const override { return fSys ? fSys->name() : "Fortuan Bridge"; }
  std::string error() const override { return fSys ? fSys->error() : std::string(); }
  std::vector<ctl::MidiPort> ports() override {
    std::vector<ctl::MidiPort> v = fSys ? fSys->ports() : std::vector<ctl::MidiPort>();
    if (fThere) {
      v.push_back({kIn, "Fortuan Bridge", "Fortuan", true, false});
      v.push_back({kOut, "Fortuan Bridge", "Fortuan", false, false});
    }
    return v;
  }
  bool open(const std::string& id) override { return id == kIn || id == kOut ? fThere : fSys && fSys->open(id); }
  void close(const std::string& id) override { if (id != kIn && id != kOut && fSys) fSys->close(id); }
  bool send(const std::string& id, const uint8_t* b, size_t n) override {
    if (id != kOut) return fSys && fSys->send(id, b, n);
    if (!fThere || n < 1 || n > 3) return false;  // no SysEx through a plug-in
    fApp.arrangement()->engine().dawSend(b, (int)n);
    return true;
  }
  bool sendAt(const std::string& id, const uint8_t* b, size_t n, int64_t atNs) override { return id != kOut && fSys && fSys->sendAt(id, b, n, atNs); }

  bool of(const AppCore& app) const { return &app == &fApp; }
  void look() {
    ui::ArrangeScreen* A = fApp.arrangement();
    if (!A) return;
    song::Engine& E = A->engine();
    if (!fListening) {  // once the app stands
      fListening = true;
      installBridgePlugins();
      { std::lock_guard<std::mutex> g(heard().m); heard().host = &fApp.host(); heard().direct = direct; }
      E.dawHear(&hearMidi, nullptr);
      E.dawListen(&wakeApp, nullptr);
    }
    const song::Engine::DawNow now = E.dawNow();
    if (now.there != fThere) {
      fThere = now.there;
      fPlaying = false;
      fBpm = 0;
      fApp.openAudioDevice(false);  // to the DAW, or back to the chosen output
      fApp.ui().notify(fThere ? "Playing through your other DAW" : "Other DAW left: sound is back here", 1);
      if (onPortsChanged) onPortsChanged();
    }
    drain();
    if (!fThere) return;
    song::Song* S = songOf(fApp);
    // the DAW leads the tempo, unless the song has tempo changes of its own
    if (S && now.bpm > 0 && (now.bpm != fBpm || S != fSong)) {
      fBpm = now.bpm;
      fSong = S;
      if (!S->tempo.on() && std::fabs(S->bpm - now.bpm) > 1e-6) {
        S->endGesture();
        S->setBpm(std::clamp(now.bpm, 20.0, 999.0), true);
        S->endGesture();
        A->edited(true);
      }
    }
    if (now.playing != fPlaying) {
      fPlaying = now.playing;
      if (fPlaying) A->engineStarted();  // a stop shows by itself: the engine says it stands
    }
  }

 private:
  void drain() {
    std::vector<ctl::MidiIn> in;
    std::vector<int64_t> at;
    { std::lock_guard<std::mutex> g(heard().m); in.swap(heard().in); at.swap(heard().at); }
    for (size_t i = 0; i < in.size(); ++i) deliver(kIn, in[i], at[i]);
  }
  std::unique_ptr<ctl::MidiSystem> fSys;
  AppCore& fApp;
  bool fListening = false, fThere = false, fPlaying = false;
  double fBpm = 0;
  const song::Song* fSong = nullptr;
};

}  // namespace

std::unique_ptr<ctl::MidiSystem> dawMidi(std::unique_ptr<ctl::MidiSystem> system, AppCore& app) {
  return std::make_unique<DawMidi>(std::move(system), app);
}

void dawLook(AppCore& app) {
  if (gDaw && gDaw->of(app)) gDaw->look();
}

}  // namespace fn::rest
