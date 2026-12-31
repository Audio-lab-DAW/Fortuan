// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Ableton Link in the app (rest/link_sync.cpp): what others change reaches the song, what is changed here reaches them, and
// nothing goes round in circles. No network: song::Engine::linkSim is what the others do. The sound's half: native/tests/link_check.cpp,
// the network's: native/tests/link_net.cpp.   fortuan_native_link_test --out DIR      (exit 0 = every check passed)
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "arrange/arrange.h"
#include "arrange/frame_bars.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "frame/settings.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "rest/rest.h"
#include "rest/rest_util.h"
#include "song/engine.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct AppHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  double at = 0, due = -1;  // the timer
  void callLater(double s) override { if (due < 0 || at + s < due) due = at + s; }
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void saveFileDialog(const std::string&, std::function<void(std::string)> done) override { done(""); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};
}  // namespace


int main(int argc, char** argv) {
  std::string out = "link-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::error_code ec;
  fs::remove_all(out, ec);
  fs::create_directories(out + "/set");
  AppHost host;
  host.dir = out + "/set";
  auto app = std::make_unique<AppCore>(host, 0, false);
  const int W = 1500, H = 900;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2));
  double now = 0;
  int drawn = 0, looks = 0;
  auto frames = [&](int n) {
    drawn = looks = 0;
    for (int i = 0; i < n; ++i) {
      now += 1 / 60.0;
      host.at = now;
      if (host.due >= 0 && now >= host.due - 1e-6) { host.due = -1; ++looks; rest::linkTimeUp(*app, now); }
      if (!app->needsFrame(now)) continue;
      ++drawn;
      app->draw(surf->getCanvas(), W * 2, H * 2, 2, now);
      app->frameDone({2.0, -1, 16.7});
    }
  };
  auto shot = [&](const std::string& name) {
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now, true);
    auto im = surf->makeImageSnapshot();
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    SkPixmap pm;
    if (im && im->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  check(app->newSong("beat"), "a new song opens");
  frames(60);
  ui::ArrangeScreen* A = app->arrangement();
  song::Song* S = A->song();
  song::Engine& E = A->engine();
  auto& P = app->frame().prefs;
  auto& R = app->frame().cmds;
  auto& L = E.linkSim;
  ui::LinkSign* sign = A->linkSign();
  L.can = true;

  check(P.text("link.on") == "off" && !E.linkWant.on && !L.on, "Disabled until somebody enables it");
  check(sign && sign->hidden(), "and no sign in the bar");
  frames(60);
  frames(60);
  const int before = drawn;

  // ---- alone
  S->setBpm(100);
  A->edited(true);
  P.set("link.on", frame::Json("on"));
  frames(30);
  check(L.on && E.linkWant.startStop && E.linkWant.bar == S->barBeats(), "Enabled: the engine is told, with the bar's length");
  check(!sign->hidden() && sign->others() == 0, "the sign is there, nobody else yet");
  check(S->bpm == 100 && L.bpm == 100, "alone: the network has the song's tempo");
  A->setBpm(104.5);
  frames(20);
  check(L.bpm == 104.5, "a tempo set here goes out");
  frames(60);
  frames(60);
  const int still = drawn, asked = looks;
  check(still == before && asked >= 3 && asked <= 5, "nothing changes: no frame is drawn, and 4 looks a second at the network (" + std::to_string(still) + ", " + std::to_string(asked) + ")");

  // ---- others
  L.peers = 2;
  L.bpm = 127.000003;   // the network counts whole microseconds a beat
  frames(20);
  check(S->bpm == 127, "the others' tempo comes into the song, as a round number (" + std::to_string(S->bpm) + ")");
  check(sign->others() == 2, "the sign counts them");
  frames(60);
  L.bpm = 90; frames(4); L.bpm = 91; frames(4); L.bpm = 92.25; frames(60);
  check(S->bpm == 92.25, "somebody turns the tempo: the song goes along");
  A->undo();
  frames(6);
  check(S->bpm == 127 && L.bpm == 127, "Undo takes the whole turn back, for everyone (" + std::to_string(S->bpm) + ")");
  for (int i = 0; i < 20; ++i) { S->setBpm(110 + i, true); A->edited(true); frames(2); }
  S->endGesture();
  frames(10);
  check(S->bpm == 129 && L.bpm == 129, "a drag here is never pulled back");
  L.bpm = 1200;
  frames(60);
  check(S->bpm == 999 && L.bpm == 1200, "a tempo no song can have: as near as it goes, without a fight");
  L.bpm = 120;
  frames(60);
  check(S->bpm == 120, "and back");

  // ---- Play and Stop
  L.playing = true;
  frames(6);
  check(A->playing() && E.linkJoins == 1, "somebody presses Play: the song starts");
  frames(40);
  L.playing = false;
  frames(6);
  check(!A->playing(), "somebody presses Stop: it stops");
  A->togglePlay();   // here: the engine tells the others a moment later
  frames(3);
  check(A->playing(), "Play here is not taken back before the others know");
  L.playing = true;
  frames(40);
  A->pressStop();
  frames(3);
  A->togglePlay();
  L.playing = false;
  frames(3);
  L.playing = true;
  frames(40);
  check(A->playing(), "Stop and Play at once: it plays on");
  P.set("link.startStop", frame::Json(false));
  frames(6);
  L.playing = false;
  frames(40);
  check(!E.linkWant.startStop && A->playing(), "start and stop together off: everyone presses their own");
  A->pressStop();
  frames(30);
  P.set("link.startStop", frame::Json(true));
  P.set("link.on", frame::Json("off"));
  frames(10);
  check(!L.on && sign->hidden(), "Disabled: off, and the sign is gone");
  L.playing = true;
  P.set("link.on", frame::Json("on"));
  frames(40);
  check(L.on && !A->playing(), "joining while the others play does not start the song");
  L.playing = false;
  frames(30);

  // ---- a song with tempo changes of its own
  S->setTempoMap({{0, 120}, {8, 140}}, false);
  A->edited(true);
  frames(10);
  L.bpm = 90;
  frames(60);
  check(S->bpm == 120 && S->tempo.pts.size() == 2, "a song with tempo changes keeps them");
  A->play(0);
  frames(90);
  check(std::fabs(L.bpm - 120) < 1e-6, "and leads while it plays (" + std::to_string(L.bpm) + ")");
  A->pressStop();

  // ---- sound over the network
  auto pressIn = [&](const std::string& label) {  // a button of the window
    std::function<bool(ui::View*)> go = [&](ui::View* v) {
      if (!v->hidden() && v->describe() == label) {  // a button comes before the words on it
        auto* b = static_cast<ui::Button*>(v);
        if (b->onClick) b->onClick();
        return true;
      }
      for (auto& k : v->children()) if (go(k.get())) return true;
      return false;
    };
    rest::Sheet* sh = rest::findSheet("abletonlink");
    const bool ok = sh && go(sh);
    frames(30);
    return ok;
  };
  check(!E.linkSoundNow.on, "sound stays off with Link on");
  P.set("link.audio", frame::Json("on"));
  frames(30);
  check(E.linkSoundNow.on && E.linkSoundNow.mix && E.linkSoundNow.from.empty(), "Link Audio Enabled: the mix is offered, nothing comes in");
  E.linkOffers = {{"Live", "Drums"}, {"Live", "Bass"}};
  R.run("link.panel");
  frames(30);
  const size_t had = S->tracks.size();
  check(pressIn("Add track"), "the window lists what others send");
  check(S->tracks.size() == had + 1 && S->tracks.back().name == "Drums", "Add track: a new audio track with its name");
  check(P.text("audio.input") == "link" && E.inputIsNetwork && E.linkSoundNow.from.size() == 1 && E.linkSoundNow.from[0].name == "Drums", "which listens to it");
  A->selectTrack(0);
  check(pressIn("Add selected") && E.linkSoundNow.tracks.size() == 1 && E.linkSoundNow.tracks[0].id == S->tracks[0].id, "a track of ours goes out by itself");
  shot("link-sound");
  check(pressIn("Stop") && E.linkSoundNow.from.empty() && S->tracks.size() == had + 1, "Stop: no more sound, the track stays");
  P.set("link.audio", frame::Json("off"));
  frames(30);
  check(!E.linkSoundNow.on, "Disabled: nothing goes out");

  // ---- the window
  check(R.find("link.panel") != nullptr, "command link.panel");
  L.waitBeats = 2;
  R.run("link.panel");
  frames(30);
  rest::Sheet* sh = rest::findSheet("abletonlink");
  check(sh && sh->note->text().rfind("Enabled. 2 others", 0) == 0, "the window says how many play along: " + (sh ? sh->note->text() : ""));
  check(sign->waits(), "Play waits for the bar: the sign shows it");
  shot("link-window");
  frame::openSettings(app->ui(), P, {}, "midi", "Ableton Link");
  frames(40);
  shot("link-settings");
  app.reset();
  check(true, "the app closes with Link on");
  std::printf("%s\n", gFails ? (std::to_string(gFails) + " failed").c_str() : "0 failed");
  return gFails ? 1 : 0;
}
