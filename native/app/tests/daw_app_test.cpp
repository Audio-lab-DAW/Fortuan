// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge in the running app (rest/daw_bridge.cpp): a plug-in's half plays the DAW; the app with the linked engine (on the
// null device where there is no card) must move its output there, take the tempo, show Play, hear the DAW's keys and go back.
// The sound's half to the sample: native/tests/daw_bridge_check.cpp.   fortuan_native_daw_app_test --out DIR   (exit 0 = passed)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../bridge/bridge_client.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "include/core/SkSurface.h"
#include "platform/fontmgr.h"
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
void env(const char* name, const std::string& v) {
#if defined(_WIN32)
  _putenv_s(name, v.c_str());
#else
  setenv(name, v.c_str(), 1);
#endif
}
struct AppHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void callLater(double) override {}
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
  std::string out = "daw-app-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::error_code ec;
  fs::remove_all(out, ec);
  fs::create_directories(out + "/set");
  fs::create_directories(out + "/home");
  out = fs::absolute(out).string();
  env("HOME", out + "/home");  // the plug-ins the app carries go in here
  env("LOCALAPPDATA", out + "/home");
  env("FORTUAN_DAW_NAME", "fortuan-daw-test-" + std::to_string(al::daw::myPid()));
  song::useThalamus(argv[0]);
  AppHost host;
  host.dir = out + "/set";
  auto app = std::make_unique<AppCore>(host, 0, true);
  const int W = 1200, H = 800;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H));
  double now = 0;
  check(app->newSong("beat"), "a new song opens");
  ui::ArrangeScreen* A = app->arrangement();

  al::daw::Client daw;
  const uint32_t n = 256;
  const double rate = 48000;
  std::vector<float> buf((size_t)n * al::daw::OUT_CH), silence(n, 0.f);
  float* outs[al::daw::OUT_CH];
  for (int c = 0; c < al::daw::OUT_CH; ++c) outs[c] = buf.data() + (size_t)c * n;
  const float* ins[2] = {silence.data(), silence.data()};
  al::daw::Transport t{false, 0, 100};
  bool plugged = false;
  double peak = 0;
  auto next = std::chrono::steady_clock::now();
  auto run = [&](double seconds) {  // the DAW's blocks in real time, with the app's frames between them
    peak = 0;
    for (int i = 0, k = (int)(seconds * rate / n); i < k; ++i) {
      if (plugged) {
        daw.process(ins, outs, n, t, false, [](uint32_t, const uint8_t*, int) {});
        for (uint32_t s = 0; s < n * 2; ++s) peak = std::max(peak, (double)std::fabs(buf[s]));
        if (t.playing) t.beat += n * t.bpm / (60 * rate);
      }
      next += std::chrono::microseconds((int)(n * 1e6 / rate));
      std::this_thread::sleep_until(next);
      if (i % 3) continue;
      now += 3 * n / rate;
      app->engineReady();
      if (!app->needsFrame(now)) continue;
      app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 16.7});
    }
  };

  run(1.5);
  check(!A->engine().dawNow().there && !A->playing(), "no DAW yet");
  const double own = A->song()->bpm;
  plugged = daw.activate(rate, n);
  check(plugged, "the plug-in starts");
  run(2);
  check(A->engine().dawNow().there && daw.state == al::daw::Client::Connected, "the app is in the DAW");
  check(own != 100 && std::fabs(A->song()->bpm - 100) < 1e-6, "the DAW's tempo is the song's");

  const uint8_t on[3] = {0x90, 36, 110}, off[3] = {0x80, 36, 0};
  run(0.3);
  daw.midiIn(0, on, 3);
  run(0.6);
  const double key = peak;
  daw.midiIn(0, off, 3);
  check(key > 0.001, "a key played in the DAW sounds (peak " + std::to_string(key) + ")");

  t.playing = true;
  run(2);
  check(A->playing(), "the DAW plays: so does Fortuan");
  check(std::fabs(A->engine().beat(now) - t.beat) < 0.5, "at the DAW's place (" + std::to_string(A->engine().beat(now)) + " / " + std::to_string(t.beat) + ")");
  check(peak > 0.01, "and its sound is in the DAW");
  t.playing = false;
  run(1);
  check(!A->playing(), "the DAW stops: so does Fortuan");
  check(daw.bad == 0 && daw.checked > 48000, "bit for bit (" + std::to_string(daw.bad) + " of " + std::to_string(daw.checked) + " frames not)");

  daw.deactivate();
  plugged = false;
  run(1.5);
  check(!A->engine().dawNow().there, "the plug-in leaves: the app is on its own again");
  if (fs::is_directory(fs::path(argv[0]).parent_path() / "daw-bridge", ec))  // made by the window app's build
    check(fs::exists(out + "/home/.clap/Fortuan Bridge.clap", ec) || fs::exists(out + "/home/Programs/Common/CLAP/Fortuan Bridge.clap", ec) ||
              fs::exists(out + "/home/Library/Audio/Plug-Ins/CLAP/Fortuan Bridge.clap", ec),
          "the app put its plug-ins where DAWs look");
  app.reset();
  std::printf("%s\n", gFails ? "FAIL" : "PASS");
  return gFails ? 1 : 0;
}
