// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: OSC on the whole app (AppCore, the real song): the messages byte for byte, who is heard and who is not, what a phone
// gets back, over real sockets on this computer. Run by fortuan_native_ctl_test.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "ctl/controllers.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "rest/rest.h"
#include "rest/rest_util.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ctl;
using osc::Msg;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s osc: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct AppHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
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
std::vector<Msg> read(const std::string& p) { return osc::parse((const uint8_t*)p.data(), p.size()); }
}  // namespace

int oscAppChecks(const std::string& out) {
  // ---- the messages
  const std::string one = osc::write(Msg("/track/1/volume", 0.5));
  check(one == std::string("/track/1/volume\0,f\0\0\x3f\0\0\0", 24), "a number is written as the standard says");
  auto r = read(one);
  check(r.size() == 1 && r[0].addr == "/track/1/volume" && r[0].args.size() == 1 && std::fabs(r[0].args[0].num - .5) < 1e-6, "and read back");
  r = read(osc::write(Msg("/section", std::string("Verse"))));
  check(r.size() == 1 && r[0].args[0].isText && r[0].args[0].text == "Verse", "a text too");
  r = read(std::string("/a\0\0,TiF\0\0\0\0\0\0\0\7", 16));
  check(r.size() == 1 && r[0].args.size() == 3 && r[0].args[0].num == 1 && r[0].args[1].num == 7 && r[0].args[2].num == 0, "true, a whole number and false");
  std::vector<Msg> many;
  for (int i = 0; i < 200; ++i) many.push_back(Msg("/track/" + std::to_string(i) + "/volume", i / 200.));
  size_t n = 0;
  bool fits = true;
  for (auto& b : osc::bundles(many)) { fits &= b.size() <= 1400; n += read(b).size(); }
  check(fits && n == 200, "200 messages go out in bundles small enough for any network");
  bool calm = read("").empty() && read("hello").empty() && read(std::string(2000, '\xff')).empty();
  for (size_t k = 0; k < one.size(); ++k) for (auto& m : read(one.substr(0, k))) calm &= m.args.empty();  // the address alone may stand: it moves nothing
  std::string big = osc::bundles(many)[0];
  uint32_t seed = 7;
  for (int k = 0; k < 20000; ++k) {  // broken in every place: it must only not crash or run away
    std::string b = big;
    for (int j = 0; j < 4; ++j) { seed = seed * 1664525u + 1013904223u; b[seed % b.size()] = (char)(seed >> 24); }
    calm &= read(b).size() < 1000;
  }
  check(calm, "broken packets do no harm");
  check(read(osc::write(Msg("/tempo", std::numeric_limits<double>::quiet_NaN()))).empty(), "a number that is none is left out");
  uint32_t ip = 0, home = 0, far_ = 0;
  check(osc::ipOf("192.168.1.20", home) && osc::ipText(home) == "192.168.1.20" && !osc::ipOf("192.168.1.256", ip) && !osc::ipOf("example.com", ip) && !osc::ipOf("1.2.3", ip), "addresses are read strictly");
  check(osc::nearby(home) && osc::ipOf("8.8.8.8", far_) && !osc::nearby(far_), "only addresses of a home or studio network count as nearby");

  // ---- the app
  std::error_code ec;
  fs::remove_all(out + "/osc", ec);
  fs::create_directories(out + "/osc");
  AppHost host;
  host.dir = out + "/osc";
  auto app = std::make_unique<AppCore>(host, 0, false);
  const int W = 1200, H = 800;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H));
  double now = 0;
  auto drawn = std::chrono::steady_clock::now();
  auto frames = [&](int k) {
    for (int i = 0; i < k; ++i) {
      const auto real = std::chrono::steady_clock::now();
      now += std::max(1 / 60.0, std::chrono::duration<double>(real - drawn).count());
      drawn = real;
      if (!app->needsFrame(now)) continue;
      app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 16.7});
    }
  };
  OscRemote& O = app->controllers()->osc();
  auto wait = [&](int ms = 80) { for (int i = 0; i < ms / 10; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); O.pump(); frames(1); } };
  auto shot = [&](const std::string& name) {
    SkFILEWStream f((out + "/" + name).c_str());
    SkPixmap pm;
    if (surf->makeImageSnapshot()->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  check(app->newSong("beat"), "a new song opens");
  frames(5);
  ui::ArrangeScreen* A = app->arrangement();
  song::Song* S = A->song();
  Model& M = app->controllers()->hub().model();
  check(!O.on(), "OSC is off until the user switches it on");

  // ---- what the addresses do
  auto say = [&](const std::string& a, double v) { return O.apply(Msg(a, v)); };
  const std::string t0 = S->tracks[0].id;
  check(say("/track/1/volume", .5) && std::fabs(M.param("hd:" + t0).norm - .5) < .001, "/track/1/volume is the place of the fader");
  check(say("/track/1/volume", 7) && std::fabs(M.param("hd:" + t0).norm - 1) < .001, "and never goes past its end");
  check(say("/track/1/pan", .25) && std::fabs(M.param("hp:" + t0).norm - .25) < .001, "/track/1/pan");
  check(say("/track/2/mute", 1) && S->tracks[1].mute && say("/track/2/mute", 0) && !S->tracks[1].mute, "/track/2/mute 1 and 0");
  check(say("/track/2/solo", 1) && S->tracks[1].solo && say("/track/2/solo", 0) && !S->tracks[1].solo, "/track/2/solo");
  check(say("/track/2/select", 1) && A->selTrack == 1 && say("/track/1/select", 0) && A->selTrack == 1, "/track/2/select; a button let go does nothing");
  check(say("/tempo", 131) && std::fabs(S->bpm - 131) < 1e-6 && say("/tempo", 1e9) && S->bpm <= 999, "/tempo, in its range");
  say("/tempo", 120);
  check(say("/bar", 3) && std::fabs(M.beat() - 8) < 1e-6 && say("/home", 1) && M.beat() == 0, "/bar 3 and /home");
  check(say("/play", 0) && !M.playing() && say("/play", 1) && M.playing() && say("/stop", 1) && !M.playing(), "/play and /stop; 0 is a button let go");
  const auto d = app->controllers()->hub().follow().device();
  check(!d.ids.empty() && say("/knob/1", .3) && std::fabs(M.param(d.ids[0]).norm - .3) < .1, "/knob/1 turns " + d.name());
  bool no = true;
  for (const char* a : {"/nothing", "/", "/track/0/volume", "/track/999/volume", "/track/1", "/track/1/delete", "/track/x/volume", "/knob/9", "/knob/1/2", "/quit", "/file/open", "/command/project.new",
                        "/track/1/volume/extra", "/track/99999999999999/mute"}) no &= !say(a, 1);
  check(no, "unknown addresses do nothing: no way to open, save, delete or close");
  no = true;
  for (const char* a : {"/track/1/volume", "/knob/1", "/master/volume"}) no &= !O.apply(Msg(a, std::string("loud")));
  check(no, "a text where a number belongs does nothing");
  frames(60);
  const size_t u0 = S->history().undoSteps().size();
  say("/track/1/volume/z", 1);
  for (double v : {.2, .3, .4}) { say("/track/1/volume", v); frames(20); }
  say("/track/1/volume/z", 0);
  frames(60);
  check(S->history().undoSteps().size() == u0 + 1, "a finger on the fader: one undo step");

  // ---- over the network: this computer stands for the phone
  uint32_t me = 0;
  osc::ipOf("127.0.0.1", me);
  osc::Port phone;
  std::string err;
  int in = 19000, back = 19001;
  while (back < 19400 && !phone.open(back, {}, err)) back += 2;
  phone.allow({me});
  O.setAnswers(back);
  for (; in < 19400; in += 2) { O.setPort(in); O.setOn(true); if (O.on()) break; }
  check(O.on() && phone.isOpen(), "it listens (port " + std::to_string(in) + ") " + O.error());
  osc::Port second;
  check(!second.open(in, {}, err) && !err.empty(), "a taken port is told: " + err);
  std::map<std::string, osc::Arg> has;
  int came = 0;
  auto listen = [&] {
    std::set<uint32_t> x;
    for (auto& p : phone.take(x)) for (auto& m : osc::parse((const uint8_t*)p.bytes.data(), p.bytes.size())) { has[m.addr] = m.args[0]; ++came; }
  };
  auto tell = [&](const Msg& m) { phone.send(me, in, osc::write(m)); };
  const double before = M.param("hd:" + t0).norm;
  int asked = 0;
  auto ask = O.onAsk;
  O.onAsk = [&](uint32_t who) { ++asked; if (ask) ask(who); };
  for (int k = 0; k < 5; ++k) tell(Msg("/track/1/volume", .9));
  tell(Msg("/play", 1));
  wait(200);
  listen();
  check(M.param("hd:" + t0).norm == before && !M.playing() && !came, "a stranger changes nothing and hears nothing");
  check(asked == 1 && O.devices().count(me) && O.devices().at(me) == OscRemote::Is::Asks, "the user is asked, once");
  app->frame().cmds.run("osc.panel");
  frames(20);
  check(rest::findSheet("osc") != nullptr, "the OSC window opens");
  shot("osc-asks.png");
  O.set(me, OscRemote::Is::Allowed);
  wait(200);
  listen();
  check(has.count("/track/1/name") && has["/track/1/name"].text == S->tracks[0].name && has.count("/tempo") && std::fabs(has["/tempo"].num - 120) < 1e-3 && has.count("/knob/1/name") && has.count("/device"),
        "allowed: the phone gets the whole picture");
  check(M.param("hd:" + t0).norm == before, "what it sent before it was allowed stays forgotten");
  frames(20);
  shot("osc-allowed.png");
  tell(Msg("/track/1/volume", .6));
  wait(100);
  check(std::fabs(M.param("hd:" + t0).norm - .6) < .001, "now its fader works");
  came = 0;
  has.clear();
  listen();
  check(!has.count("/track/1/volume"), "its own move is not sent back while it moves");
  wait(2500);
  listen();
  came = 0;
  wait(300);
  listen();
  check(came == 0, "nothing changes: nothing is sent");
  has.clear();
  A->turnKnob("t:" + S->tracks[1].id + ":vol", 0.5);
  wait(200);
  listen();
  check(has.count("/track/2/volume") && came <= 3, "a fader moved in Fortuan moves on the phone, and only that is sent");
  M.play();
  wait(600);
  has.clear();
  wait(600);
  listen();
  check(has.count("/beat") && has.count("/count") && has.count("/time"), "while the song plays the lights get the count and the time");
  M.stop();
  wait(300);
  listen();
  check(has.count("/play") && has["/play"].num == 0, "and hear that it stopped");

  // ---- a flood, and what is kept
  for (int k = 0; k < 3000; ++k) tell(Msg("/track/1/volume", (k % 100) / 100.));
  tell(Msg("/track/1/volume", .42));
  wait(300);
  check(O.on() && app->controllers()->hub().model().tracks().size() == S->tracks.size(), "3000 messages at once do no harm");
  check(O.setSendTo("8.8.8.8:7000") != "" && O.setSendTo("visuals") != "" && O.setSendTo("192.168.1.30") != "" && O.sendTo().empty(), "lights and visuals: only an address and port of the own network");
  check(O.setSendTo("127.0.0.1:" + std::to_string(back)).empty(), "and a right one is taken");
  O.set(me, OscRemote::Is::Blocked);
  const double v1 = M.param("hd:" + t0).norm;
  tell(Msg("/track/1/volume", .11));
  wait(200);
  check(std::fabs(M.param("hd:" + t0).norm - v1) < .002 && asked == 1, "Block: not heard, and not asked about again");
  O.setSendTo("");
  has.clear();
  listen();
  has.clear();
  came = 0;
  M.setBpm(99);
  wait(200);
  listen();
  check(!came, "and gets nothing");
  O.set(me, OscRemote::Is::Always);
  check(app->frame().prefs.text("osc.allowed") == "127.0.0.1", "Always is remembered");
  O.setOn(false);
  tell(Msg("/track/1/volume", .11));
  wait(100);
  check(std::fabs(M.param("hd:" + t0).norm - v1) < .002 && !O.on() && !app->frame().prefs.flag("osc.on"), "switched off: nothing is heard");

  // ---- what it costs on a large song
  while (S->tracks.size() < 60) {
    std::vector<int> ts;
    for (int k = 0; k < (int)S->tracks.size(); ++k) ts.push_back(k);
    S->duplicateTracks(ts);
  }
  A->edited(true);
  frames(3);
  O.setOn(true);
  O.set(me, OscRemote::Is::Allowed);
  has.clear();
  double longest = 0;
  int ticks = 0;
  const int shown = std::min(128, (int)S->tracks.size());
  auto whole = [&] {
    for (int k = 1; k <= shown; ++k) if (!has.count("/track/" + std::to_string(k) + "/pan")) return false;
    return true;
  };
  for (int k = 0; k < 400 && !whole(); ++k, ++ticks) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (O.nextDue() < 0) break;
    const auto a0 = std::chrono::steady_clock::now();
    O.tick();
    longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a0).count());
    listen();
  }
  std::printf("     osc: %d tracks, the whole picture in %d ticks, the longest %.2f ms\n", (int)S->tracks.size(), ticks, longest);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));  // the last ones are still on their way
  listen();
  std::string gone;
  for (int k = 1; k <= shown; ++k) if (!has.count("/track/" + std::to_string(k) + "/pan")) gone += " " + std::to_string(k);
  check(whole(), "a large song comes in parts, whole" + (gone.empty() ? "" : ", missing:" + gone));
  // the network loses a message: what changed comes once more
  for (int k = 0; k < 400 && O.nextDue() >= 0; ++k) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); O.tick(); listen(); }
  M.setMute(2, !S->tracks[2].mute);
  A->edited(true);
  auto told = [&] { listen(); return has["/track/3/mute"].num == (S->tracks[2].mute ? 1 : 0); };
  bool first = false;  // a round over 104 tracks takes a third to half a second, by the computer's speed; the second time comes a second later
  for (int k = 0; k < 16 && !(first = told()); ++k) wait(50);
  has.clear();
  wait(1500);
  listen();
  check(first && has.count("/track/3/mute") && has["/track/3/mute"].num == (S->tracks[2].mute ? 1 : 0), "a change is sent a second time, in case the network lost the first");
  has.clear();
  came = 0;
  wait(1500);
  listen();
  check(came == 0, "and then no more");
  O.setOn(false);
  return gFails;
}
