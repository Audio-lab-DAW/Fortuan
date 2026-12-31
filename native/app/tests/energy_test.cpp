// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: checks of the Energy saver (core/energy.h, core/energy_app.cpp, docs/native-ui/energy-saver.md).
//   fortuan_native_energy_test --out DIR   (exit code 0 = every check passed; PNGs go to DIR)
// First the logic alone (no window, its own clock), then the app: what the settings and the computer's battery change in it,
// the leaf in the top bar, the notices, and that the playhead's line goes on between two real pictures.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <chrono>
#include <tuple>
#include <vector>

#include "arrange/arrange.h"
#include "arrange/live_icons.h"
#include "arrange/settings_mark.h"
#include "core/app_core.h"
#include "core/ui/anim.h"
#include "core/ui/materials.h"
#include "devices/heard.h"
#include "frame/frame.h"
#include "frame/settings.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "song/engine.h"
#include "song/song.h"
#ifdef __linux__
#include "platform/linux/power_files.h"
#endif

namespace fs = std::filesystem;
using namespace fn;
using frame::Json;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
using Mode = Energy::Mode;

// ------------------------------------------------------------------------------------------------- the logic alone
struct E1 : Energy {
  double t = 100;
  E1() { clock = [this] { return t; }; }
};

void logic() {
  std::puts("\n== the logic");
  check(Energy::modeOf("off") == Mode::Off && Energy::modeOf("auto") == Mode::Auto && Energy::modeOf("on") == Mode::On && Energy::modeOf("x") == Mode::Off, "The setting's three words, anything else is Off");
  {
    E1 e;
    e.set(Mode::Off, {});
    for (const Energy::Power& p : {Energy::Power{}, {1, 50, 1}, {1, 5, 1}, {0, 100, 1}}) {
      e.power(p);
      e.t += 5;
      check(!e.active() && !e.wanted() && !e.strong() && e.frames() == 0 && e.meters() == 0 && !e.plain() && !e.lightest() && !e.still() && !e.restsBehind() &&
                !e.engineRests() && !e.jobsWait() && !e.sign() && e.notice().empty(), "Off: nothing is asked of anything, whatever the computer says");
    }
    check(e.state() == "Off", "and says so");
  }
  {
    E1 e;
    e.set(Mode::On, {});
    check(e.active() && !e.strong() && e.frames() == 30 && e.meters() == 15 && e.plain() && !e.lightest() && e.still() && e.restsBehind() && e.engineRests() && e.jobsWait() && e.sign(), "On: saves, also where nothing is known of the battery");
    check(e.state() == "On: always", "On says always");
    e.power({1, 64, 0});
    check(e.state() == "On: always, battery 64 %", "with the battery's level when it runs on it");
  }
  {
    E1 e;
    e.set(Mode::Auto, {});
    check(!e.active() && e.state() == "Off: power source not known", "Auto without an answer: full speed");
    e.power({1, 64, 0});
    check(e.active() && e.reason() == "on battery" && e.state() == "On: on battery, 64 %", "Auto on battery saves");
    e.power({0, 64, 0});
    check(!e.active() && e.state() == "Off: plugged in", "Auto plugged in: full speed");
    e.power({0, 64, 1});
    check(e.active() && e.state() == "On: low power mode", "Auto plugged in with the computer's low power mode saves");
    e.power({1, 64, 1});
    check(e.active() && e.reason() == "on battery", "both: the battery is the reason");
    E1 d;
    d.set(Mode::Auto, {});
    d.power({0, -1, 0});
    check(!d.active() && d.state() == "Off: no battery", "Auto on a desktop: full speed");
    d.power({0, -1, 1});
    check(d.active() && !d.strong(), "and saves with the system's own low power mode");
    d.power({-1, -1, 1});
    check(d.active(), "also where only that is known");
  }
  {
    E1 e;
    e.set(Mode::Auto, {});
    e.power({1, 20, 0});
    check(e.active() && !e.strong(), "20 %: not stronger yet");
    e.power({1, 19, 0});
    e.touched();
    check(e.strong() && e.frames() == 30 && e.meters() == 10 && e.lightest() && e.plain(), "19 %: 30 frames flat, meters 10, the lightest look");
    check(e.state() == "On: on battery, 19 %, saves more", "and it is said");
    e.power({0, 19, 1});
    check(e.active() && !e.strong() && !e.lightest() && e.meters() == 15, "charging at 19 %: not stronger");
    e.power({1, -1, 0});
    check(e.active() && !e.strong(), "a level nobody knows is not low");
    Energy::Parts p;
    p.lowBattery = false;
    e.set(Mode::Auto, p);
    e.power({1, 5, 0});
    check(e.active() && !e.strong() && e.meters() == 15 && !e.lightest(), "Stronger under 20 % switched off");
    p = {};
    p.look = p.frames = p.meters = false;
    e.set(Mode::Auto, p);
    check(e.strong() && !e.lightest() && e.frames() == 0 && e.meters() == 0, "a part that is off stays off with a low battery too");
  }
  {  // the nearly empty battery
    E1 e;
    e.set(Mode::Auto, {});
    auto at = [&](int battery, int percent) { e.power({battery, percent, 0}); const bool w = e.warns(); if (w) e.warned(); return w; };
    check(!at(1, 11) && at(1, 10) && !at(1, 10) && !at(1, 9) && !at(1, 3), "Warns at 10 %, once");
    check(!at(1, 14) && !at(1, 10), "a level that wavers does not warn again");
    check(!at(1, 16) && at(1, 10), "above 15 % and down again: a new warning");
    check(!at(0, 9) && at(1, 9), "plugged in and out again: a new warning");
    check(!at(1, -1) && !at(-1, 5) && !at(1, 5), "nothing for a level nobody knows");
    e.power({0, 9, 0});
    e.power({1, 8, 0});
    e.pause(true);
    check(!e.active() && e.warns(), "also while the leaf pauses the saver");
    Energy::Parts p;
    p.lowBattery = false;
    e.set(Mode::Auto, p);
    check(!e.warns() && !e.mayWarn(), "not with Stronger under 20 % off");
    e.set(Mode::Off, {});
    check(!e.warns(), "not with the saver Off");
    e.set(Mode::On, {});
    check(e.warns(), "On: as with Auto");
    e.power({0, 100, 1});
    check(!e.warns(), "never while plugged in");
  }
  {  // the parts, one by one
    E1 e;
    auto with = [&](bool Energy::Parts::*m) { Energy::Parts p; p.*m = false; e.set(Mode::On, p); };
    auto on = [&] { return int(e.frames() > 0) + (e.meters() > 0) * 2 + e.plain() * 4 + e.still() * 8 + e.engineRests() * 16 + e.jobsWait() * 32 + e.sign() * 64; };
    e.set(Mode::On, {});
    check(on() == 127, "Every part is on as it comes");
    int k = 0;
    for (auto m : {&Energy::Parts::frames, &Energy::Parts::meters, &Energy::Parts::look, &Energy::Parts::motion, &Energy::Parts::engineRest, &Energy::Parts::jobs, &Energy::Parts::sign}) {
      with(m);
      check(on() == 127 - (1 << k) && e.active() && e.restsBehind(), "Part " + std::to_string(k + 1) + " off takes away only its own");
      ++k;
    }
  }
  {  // the touch boost
    E1 e;
    e.set(Mode::On, {});
    check(e.frames() == 30, "No input yet: 30 a second");
    e.touched();
    check(e.frames() == 60, "An input: 60 at once");
    e.t += 1.4;
    check(e.frames() == 60, "for one and a half seconds");
    e.t += 0.11;
    check(e.frames() == 30, "then 30 again by itself");
    e.touched();
    e.t += 1;
    e.touched();
    e.t += 1;
    check(e.frames() == 60, "every input starts the time anew");
  }
  {  // the pause
    E1 e;
    e.set(Mode::Auto, {});
    e.power({1, 64, 0});
    e.pause(true);
    check(e.paused() && !e.active() && e.wanted() && e.sign() && e.frames() == 0 && !e.restsBehind() && !e.jobsWait(), "Paused: full speed, the leaf stays");
    check(e.state() == "Paused until plugged in", "and the line says until when");
    e.power({1, 63, 0});
    check(e.paused(), "a lower battery does not end it");
    e.pause(false);
    check(e.active(), "the second click goes on saving");
    e.pause(true);
    e.power({0, 63, 0});
    check(!e.paused() && !e.active(), "plugged in: the pause is over, and Auto is off");
    e.power({1, 62, 0});
    check(e.active(), "on battery again it saves");
    e.set(Mode::On, {});
    e.pause(true);
    e.power({0, 62, 0});
    check(!e.paused() && e.active(), "On: plugged in ends the pause, so it saves again");
    e.pause(true);
    check(e.paused() && e.state() == "Paused", "On, plugged in: a pause until the next click");
    e.set(Mode::Auto, {});
    check(!e.paused(), "another choice in Settings ends the pause");
    e.pause(true);
    check(!e.paused(), "nothing to pause while it does not save");
  }
  {  // the notices
    E1 e;
    e.set(Mode::Auto, {});
    e.power({1, 64, 0});
    e.t += 5;
    check(e.notice().empty() && e.noticeIn() < 0, "No notice at start-up");
    e.power({0, 64, 0});
    check(e.notice().empty() && std::fabs(e.noticeIn() - 2) < 1e-9, "Plugged in: not told at once");
    e.t += 1;
    e.power({1, 64, 0});
    e.t += 5;
    check(e.notice().empty(), "back within two seconds: nothing is told");
    e.power({0, 64, 0});
    e.t += 1;
    e.power({0, 65, 0});
    e.t += 1;
    check(e.notice() == "Energy saver off: plugged in", "Plugged in and it stays: told once");
    check(e.notice().empty(), "and not again");
    e.power({1, 64, 0});
    e.t += 2;
    check(e.notice() == "Energy saver on: on battery", "On battery: told");
    e.pause(true);
    e.t += 5;
    check(e.notice().empty(), "The user's own click is not told");
    e.pause(false);
    e.set(Mode::Off, {});
    e.t += 5;
    check(e.notice().empty(), "nor what the user chooses in Settings");
    e.power({0, 64, 0});
    e.t += 5;
    check(e.notice().empty(), "Off: no notices");
  }
}

#ifdef __linux__
void linuxFiles(const std::string& dir) {
  std::puts("\n== Linux: the kernel's files");
  auto put = [&](const std::string& f, const std::string& s) { fs::create_directories(fs::path(dir + "/" + f).parent_path()); std::ofstream(dir + "/" + f) << s << "\n"; };
  fs::remove_all(dir);
  auto now = [&] { return platform::PowerFiles(dir).look(); };
  check(now().battery == -1 && now().percent == -1 && now().low == -1, "No such folder: nothing is known");
  fs::create_directories(dir + "/class/power_supply");
  check(now().battery == 0 && now().percent == -1, "An empty one: a desktop");
  put("class/power_supply/hidpp/type", "Battery"); put("class/power_supply/hidpp/scope", "Device"); put("class/power_supply/hidpp/status", "Discharging"); put("class/power_supply/hidpp/capacity", "10");
  check(now().battery == 0 && now().percent == -1, "A mouse's battery is not the computer's");
  put("class/power_supply/AC/type", "Mains"); put("class/power_supply/AC/online", "0");
  put("class/power_supply/BAT0/type", "Battery"); put("class/power_supply/BAT0/status", "Discharging"); put("class/power_supply/BAT0/capacity", "64");
  check(now().battery == 1 && now().percent == 64, "A laptop on battery");
  put("class/power_supply/AC/online", "1"); put("class/power_supply/BAT0/status", "Charging");
  check(now().battery == 0 && now().percent == 64, "plugged in");
  put("firmware/acpi/platform_profile", "low-power");
  check(now().low == 1, "the desktop's Power Saver");
  put("firmware/acpi/platform_profile", "balanced");
  check(now().low == 0, "and not");
}
#endif

// ------------------------------------------------------------------------------------------------- in the app
struct TestHost : Host {
  std::string clip, dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  Energy::Power power;
  bool asks = false;
  std::vector<double> later;
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
  int onBattery() override { return power.battery; }
  int batteryPercent() override { return power.percent; }
  int lowPower() override { return power.low; }
  bool powerAsked() override { return asks; }
  void callLater(double s) override { later.push_back(s); }
};

struct Rig {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1280, 800, SkColorSpace::MakeSRGB()));
  double now = 0, clock = 1000;
  Rig(const std::string& dir) {
    fs::create_directories(dir);
    host.dir = dir;
    app = std::make_unique<AppCore>(host, 200, false);
    app->energy().clock = [this] { return clock; };
  }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    app->draw(surf->getCanvas(), 1280, 800, 1, now);
    app->frameDone({2.0, -1, dt * 1000});
  }
  void settle(double s = 0.5) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  void shot(const std::string& file) {
    settle(0.4);
    app->draw(surf->getCanvas(), 1280, 800, 1, now, true);
    SkPixmap pm;
    surf->peekPixels(&pm);
    SkFILEWStream f(file.c_str());
    SkPngEncoder::Encode(&f, pm, {});
  }
  void power(int battery, int percent, int low) { host.power = {battery, percent, low}; app->powerChanged(); }
};

struct Rates {
  double meter, cap, now, gap, mixer, history;
  float light;
  bool tex, plain, still, instant, motion;
  bool operator==(const Rates&) const = default;
};
Rates rates() {
  ui::MeterView::settling = false;  // (a sound that ends has a rate of its own, checked by itself)
  return {ui::MeterView::rate, ui::MeterView::cap, ui::MeterView::rateNow(), ui::MeterView::gapNow(), ui::MixerRate::hz, ui::HistoryView::fps, ui::LightEngine::power,
          ui::texturesOn, ui::plainLook, ui::stillNow, ui::Tween::instant, dev::Heard::motion};
}

void inApp(const std::string& out) {
  std::puts("\n== in the app");
  Rig r(out + "/settings-dir");
  AppCore& a = *r.app;
  auto& P = a.frame().prefs;
  ui::ArrangeScreen* A = a.arrangement();
  r.settle();
  check(a.openSong(std::string(FN_REPO_DIR) + "/tools/test-songs/Fractals_remake.audiolab"), "the song opens");
  r.settle();
  P.set("project.backupsInApp", Json(true));  // the copies at 10 % do not go beside the test song in the repository
  const Rates full = rates();
  check(P.text("energy.mode") == "off", "It is off as it comes");
  bool parts = true;
  for (const char* id : {"energy.frames", "energy.meters", "energy.look", "energy.motion", "energy.engineRest", "energy.jobs", "energy.lowBattery", "energy.sign"}) parts &= P.flag(id);
  check(parts, "and every part of it is ticked");
  check(full == Rates{30, 0, 30, 1 / 30.0 - 0.002, 0, 60, ui::LightEngine::kPower, true, false, false, false, true}, "Off: the rates and the look of always");
  check(a.frameDue(r.now + 0.001), "Off: no frame limit");
  check(!P.flag("performance.backgroundRest"), "Rest behind another app is off as it comes");
  a.appShown(false);
  check(rates() == full, "Off: behind another app everything goes on at full speed");
  a.appShown(true);
  P.set("performance.backgroundRest", Json(true));
  a.appShown(false);
  check(ui::MeterView::rate == 8 && ui::MixerRate::hz == 8 && ui::HistoryView::fps == 8, "with the row on it rests there as before");
  a.appShown(true);
  P.reset("performance.backgroundRest");
  r.power(1, 5, 1);
  check(rates() == full && A->leafButton()->hidden(), "Off: a low battery changes nothing, and there is no leaf");
  ui::MeterView::settling = true;
  check(ui::MeterView::rateNow() == 60 && std::fabs(ui::MeterView::gapNow() - (1 / 60.0 - 0.002)) < 1e-9, "Off: levels fall 60 times a second after Stop");
  ui::MeterView::settling = false;

  P.set("energy.mode", Json("on"));
  r.power(-1, -1, -1);
  check(ui::MeterView::rate == 15 && ui::MeterView::cap == 15 && ui::MixerRate::hz == 15 && ui::HistoryView::fps == 15 && dev::Heard::motion, "On: levels, the Mixer, histories 15 a second; instruments still move");
  ui::MeterView::settling = true;
  check(ui::MeterView::rateNow() == 15 && std::fabs(ui::MeterView::gapNow() - (1 / 15.0 - 0.002)) < 1e-9, "also while a sound ends");
  ui::MeterView::settling = false;
  check(!ui::glassLook() && ui::plainLook && ui::texturesOn && ui::LightEngine::power == ui::LightEngine::kPower, "Lighter look: no glass and no soft shadow; paper and lights stay");
  check(ui::stillNow && ui::standing() && !ui::Tween::instant, "Less motion: small moves stand, fades and slides go on");
  check(!A->settingsMark()->moves(), "the Settings mark stands");
  r.settle(0.1);
  std::printf("     the leaf: hidden %d, %.1f x %.1f at %.1f\n", A->leafButton()->hidden(), A->leafButton()->winRect().width(), A->leafButton()->winRect().height(), A->leafButton()->winRect().left());
  check(!A->leafButton()->hidden() && !A->leafButton()->paused() && A->leafButton()->winRect().width() > 20, "the leaf is in the top bar");
  r.shot(out + "/energy-on.png");
  P.set("performance.mixerRate", Json("30"));
  check(ui::MixerRate::hz == 15, "Mixer 30 a second and the saver's 15: 15");
  P.reset("performance.mixerRate");
  P.set("performance.lightest", Json(true));
  check(ui::MeterView::rate == 15 && !ui::texturesOn && ui::Tween::instant && ui::HistoryView::fps == 15, "Lightest look stays the lightest");
  P.reset("performance.lightest");
  a.appShown(false);
  check(ui::MeterView::rate == 8 && ui::MixerRate::hz == 8 && ui::HistoryView::fps == 8 && ui::MeterView::cap == 8, "On: rests behind another app, without that row");
  a.appShown(true);

  // the frames
  r.clock += 10;
  auto due = [&](double after) { return a.frameDue(r.now + after); };
  auto whole = [&] { r.now += 1; a.prepare(1280, 800, 1, r.now); a.draw(r.surf->getCanvas(), 1280, 800, 1, r.now); };
  whole();
  check(!due(1 / 60.0) && due(2 / 60.0), "On: every second refresh of a 60 Hz screen");
  a.pointer({PointerEvent::Move, 400, 300});
  check(due(1 / 60.0) && !due(1 / 120.0), "the pointer moves: 60 a second");
  r.clock += 1.6;
  check(!due(1 / 60.0) && due(2 / 60.0), "and 30 again a second and a half later, with no timer");
  P.set("performance.frameLimit", Json("30"));
  a.scroll({});
  check(!due(1 / 60.0) && due(2 / 60.0), "The user's own limit of 30 stays 30 while something is touched");
  P.reset("performance.frameLimit");
  P.set("energy.frames", Json(false));
  r.clock += 10;
  whole();
  check(due(0.001), "Fewer frames switched off: every refresh");
  P.reset("energy.frames");

  // a song plays: refreshes as the platform asks for them, a second of them on a 60 Hz screen
  auto second = [&] {
    const auto was = a.ui().stats();
    int shown = 0;
    for (int i = 0; i < 60; ++i) {
      r.now += 1 / 60.0;
      if (!a.needsFrame(r.now) || !a.frameDue(r.now) || !a.prepare(1280, 800, 1, r.now)) continue;
      a.draw(r.surf->getCanvas(), 1280, 800, 1, r.now);
      a.frameDone({2.0, -1, 1000 / 60.0});
      ++shown;
    }
    const auto now = a.ui().stats();
    return std::pair<int, int>{shown, int(now.framesDrawn - was.framesDrawn)};
  };
  A->follow = false;
  A->view().ppb = 60;
  A->play(0);
  second();
  auto [shown, drawn] = second();
  std::printf("     saver on: %d frames shown, %d of them painted\n", shown, drawn);
  check(A->playing() && shown >= 58 && drawn <= 31 && drawn >= 5, "Playing with the saver on: the playhead moves with every refresh, the pictures at 30 or less");
  a.key({});
  std::tie(shown, drawn) = second();
  check(shown >= 58, "and with every refresh while something is touched");
  r.clock += 10;
  P.set("energy.mode", Json("off"));
  second();
  std::tie(shown, drawn) = second();
  std::printf("     saver off: %d frames shown, %d of them painted\n", shown, drawn);
  check(shown >= 58, "Off: every refresh, as always");
  A->stop();
  r.settle(3);

  // Auto, the battery, the notices
  P.set("energy.mode", Json("auto"));
  r.power(0, 80, 0);
  r.clock += 5;
  a.timeUp();
  check(rates() == full && A->leafButton()->hidden(), "Auto, plugged in: full speed, no leaf");
  const size_t was = a.frame().notices.history().size();
  r.host.later.clear();
  r.power(1, 64, 0);
  check(ui::MeterView::rate == 15 && !A->leafButton()->hidden() && !r.host.later.empty(), "On battery: it saves at once");
  check(frame::settingLive()["energy.now"].value() == "On: on battery, 64 %", "the line in Settings says why");
  check(A->leafButton()->tip == "Energy saver: on battery, 64 %. Click for full speed until plugged in", "and so does the leaf");
  a.timeUp();
  check(a.frame().notices.history().size() == was, "no notice yet");
  r.clock += 2;
  a.timeUp();
  check(a.frame().notices.history().size() == was + 1 && a.frame().notices.history().front().text == "Energy saver on: on battery", "two seconds later one small notice");
  r.power(1, 12, 0);
  check(ui::MeterView::rate == 10 && ui::MixerRate::hz == 10 && ui::HistoryView::fps == 10 && !ui::texturesOn && ui::Tween::instant && ui::LightEngine::power == 0, "Under 20 %: 10 a second and the lightest look");
  whole();
  a.pointer({PointerEvent::Move, 410, 300});
  check(!due(1 / 60.0) && due(2 / 60.0), "and 30 frames also while something is touched");
  A->leafButton()->onClick();
  check(rates() == full && !A->leafButton()->hidden() && A->leafButton()->paused(), "A click on the leaf: full speed, the leaf is dim");
  r.settle(0.1);
  r.shot(out + "/energy-paused.png");
  A->leafButton()->onClick();
  check(ui::MeterView::rate == 10 && !A->leafButton()->paused(), "a second click: it saves again");
  A->leafButton()->onClick();
  r.power(0, 12, 0);
  check(rates() == full && A->leafButton()->hidden() && !a.energy().paused(), "Plugged in: the pause is over and the leaf goes");
  r.power(1, 50, 0);
  P.set("energy.sign", Json(false));
  check(A->leafButton()->hidden() && ui::MeterView::rate == 15 && P.text("ui.hide.top.energy") == "1", "Sign in top bar off: no leaf, it still saves");
  P.set("energy.sign", Json(true));
  check(!A->leafButton()->hidden(), "and back");
  A->hideControl("top.energy", true);
  check(A->leafButton()->hidden() && !P.flag("energy.sign"), "Hide in its own menu is the same switch");
  A->hideControl("top.energy", false);
  check(!A->leafButton()->hidden() && P.flag("energy.sign"), "both ways");
  check(!A->prefItem("energy.mode", "Energy saver").kids.empty(), "the menu of the CPU read-out offers the three states");

  // Linux: the app asks by itself, only while it matters
  r.host.asks = true;
  r.host.later.clear();
  P.set("energy.mode", Json("on"));
  check(r.host.later.size() == 1, "On: asked again for a low battery");
  P.set("energy.lowBattery", Json(false));
  r.clock += 31;
  r.host.later.clear();
  a.timeUp();
  check(r.host.later.empty(), "without that part it need not be asked");

  P.set("energy.mode", Json("auto"));
  check(r.host.later.size() == 1 && r.host.later[0] == 30, "Auto: asked again in 30 s");
  r.host.power = {0, 50, 0};
  a.timeUp();
  check(ui::MeterView::rate == 15 && r.host.later.size() == 1, "another call before that asks nothing");
  r.clock += 30;
  a.timeUp();
  check(ui::MeterView::rate == 30, "after 30 s the plug is seen");
  r.host.later.clear();
  a.appShown(false);
  r.clock += 40;
  a.timeUp();
  check(r.host.later.empty(), "behind another app nothing asks");
  a.appShown(true);
  r.host.asks = false;
  P.reset("energy.lowBattery");
  P.set("energy.mode", Json("off"));
  check(rates() == full, "Off again: as it was");
}

// ------------------------------------------------------------------------------------------------- 10 %: a copy of every open song
void lowBattery(const std::string& out) {
  std::puts("\n== the battery is nearly empty");
  const std::string dir = out + "/songs";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  auto files = [](const std::string& d) { std::vector<std::string> v; std::error_code ec; for (auto& e : fs::directory_iterator(d, ec)) if (e.path().extension() == ".421") v.push_back(e.path().string()); return v; };
  auto bytes = [](const std::string& f) { std::ifstream i(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(i)), {}); };
  Rig r(out + "/settings-low");
  AppCore& a = *r.app;
  auto& P = a.frame().prefs;
  ui::ArrangeScreen* A = a.arrangement();
  auto last = [&] { auto& h = a.frame().notices.history(); return h.empty() ? std::string() : h.front().text; };
  auto told = [&] { return a.frame().notices.history().size(); };
  const std::string one = dir + "/One.421", two = dir + "/Two.421", kept = out + "/settings-low/autosave", backs = dir + "/song backups";
  std::string err;
  auto add = [&] { a.frame().cmds.run("inst.fila.add"); r.settle(0.1); };
  a.newSong("");
  add();
  check(A->song()->save(one, err), "the first song has a file");
  add();
  const size_t tracks = A->song()->tracks.size();
  check(tracks >= 2 && A->song()->dirty(), "and a track that is not in it yet");
  a.newSong("");
  add();
  check(A->song()->save(two, err), "the second one too, in a tab of its own");
  a.newSong("");
  add();
  check(a.tabCount() == 3, "the third was never saved");
  r.settle();
  const std::string was1 = bytes(one), was2 = bytes(two);
  const size_t keptWas = files(kept).size();
  r.power(1, 9, 0);
  check(files(backs).empty() && files(kept).size() == keptWas, "Saver off: a battery at 9 % does nothing");
  r.power(0, 80, 0);
  P.set("energy.mode", Json("auto"));
  r.power(1, 12, 0);
  check(files(backs).empty(), "12 %: nothing yet");
  A->leafButton()->onClick();
  check(a.energy().paused(), "(the saver is paused)");
  size_t n = told();
  r.power(1, 10, 0);
  check(last() == "Battery at 10 %. Song copies saved" && told() == n + 1, "10 %: one notice: " + last());
  const auto b = files(backs);
  check(b.size() == 2, "a backup of each song that has a file, beside it");
  bool found = false;
  for (auto& f : b) if (f.find("One backup ") != std::string::npos) { song::Song s; found = s.open(f, err) && s.tracks.size() == tracks; }
  check(found, "the first one's holds what was not saved yet");
  check(files(kept).size() >= 2, "unsaved work is under File > Unsaved songs, also of the song without a file");
  check(bytes(one) == was1 && bytes(two) == was2, "nobody wrote over the songs' own files");
  r.power(1, 9, 0);
  r.clock += 5;
  a.timeUp();
  check(told() == n + 1 && files(backs).size() == 2, "9 %: not again");
  r.power(0, 9, 0);
  r.clock += 5;
  a.timeUp();
  A->play(0);
  r.settle(0.3);
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));  // the second is in a backup's name
  r.power(1, 9, 0);
  check(last() == "Battery at 9 %. Song copy comes after Stop" && files(backs).size() == 2, "while a song plays nothing is written: " + last());
  A->stop();
  r.settle(3);
  check(files(backs).size() == 4 && last() == "Battery at 9 %. Song copies saved", "after Stop it is: " + last());
}

// ------------------------------------------------------------------------------------------------- the moving line
struct Song : ui::View {
  double x = 0, speed = 120;  // points a second
  bool follows = false;       // the picture scrolls along with the line
  int painted = 0, lines = 0;
  ui::LinePos line;
  double last = -1;
  Song() { grow(); scrolls = 1; }
  bool tick(double t) override {
    if (last >= 0) x += (t - last) * speed;
    last = t;
    if (follows) invalidate();
    if (line.moved(this, x, 0, bounds().width())) overlayMoved();
    return true;
  }
  void paint(SkCanvas*, const ui::Ctx&) override { ++painted; useOverlay(); }
  void paintOverlay(SkCanvas* c, const ui::Ctx&) override { ++lines; c->drawRect(ui::LinePos::line(this, (float)x, 1, 0, bounds().height()), SkPaint(SkColors::kWhite)); }
};
struct Level : ui::View {
  int painted = 0;
  Level() { height(20); }
  bool tick(double) override { invalidate(); return true; }
  void paint(SkCanvas*, const ui::Ctx&) override { ++painted; }
};

void line(const std::string& out) {
  std::puts("\n== the playhead between two pictures");
  Rig r(out + "/settings-line");
  ui::Window w(r.host, r.app->ui().text());
  auto root = std::make_unique<ui::View>();
  auto* level = root->add<Level>();
  auto* song = root->add<Song>();
  w.setRoot(std::move(root));
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(600, 200, SkColorSpace::MakeSRGB()));
  double t = 10;
  auto go = [&](bool hold) { const bool shown = w.prepare(600, 200, 1, t, hold); if (shown) w.draw(surf->getCanvas(), 600, 200, 1, t); return shown; };
  go(false);
  song->animate();
  level->animate();
  t += 1 / 60.0;
  go(false);
  level->painted = song->painted = song->lines = 0;
  int shown = 0;
  for (int i = 0; i < 60; ++i) { t += 1 / 60.0; shown += go(i % 2 == 0); }
  check(shown == 60 && song->lines == 60, "The line moves in all 60 frames of a second");
  check(level->painted == 30, "and the picture is painted in 30 of them");
  check(w.linesMove(t) && !w.linesMove(t + 0.3), "the window knows whether a line moves");
  // the last picture with the line is the same as one painted whole
  t += 1 / 60.0;
  go(true);
  SkBitmap a, b;
  a.allocPixels(surf->imageInfo());
  b.allocPixels(surf->imageInfo());
  surf->readPixels(a, 0, 0);
  w.draw(surf->getCanvas(), 600, 200, 1, t, true);
  surf->readPixels(b, 0, 0);
  bool same = true;
  for (int y = 30; y < 200; ++y) for (int x = 0; x < 600; ++x) same &= a.getColor(x, y) == b.getColor(x, y);
  check(same, "A frame that only moved the line looks like one painted whole");
  song->follows = true;
  song->lines = shown = 0;
  t += 1 / 60.0;
  go(false);
  shown = 0;
  for (int i = 0; i < 60; ++i) { t += 1 / 60.0; shown += go(i % 2 == 0); }
  check(shown == 30, "While the song scrolls along, the line waits for its picture");
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "energy-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  std::error_code ec;
  fs::remove_all(out + "/settings-dir", ec);
  fs::remove_all(out + "/settings-line", ec);
  fs::remove_all(out + "/settings-low", ec);
  fs::create_directories(out);
  song::setSimMeters(true);
  logic();
#ifdef __linux__
  linuxFiles(out + "/sys");
#endif
  inApp(out);
  lowBattery(out);
  line(out);
  std::printf("\n%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
