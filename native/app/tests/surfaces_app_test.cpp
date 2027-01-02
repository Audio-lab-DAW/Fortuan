// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: controller templates, Mackie Control, HUI, Launchpad and APC on the whole app (AppCore, the real song), with the bytes
// such devices send and expect. Run by fortuan_native_ctl_test.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "ctl/connected.h"
#include "ctl/controllers.h"
#include "ctl/ctl_panel.h"
#include "ctl/grid.h"
#include "ctl/mackie.h"
#include "ctl/push1.h"
#include "decks/decks.h"
#include "keyboard/key_piano.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "midiwin/midiwin.h"
#include "platform/fontmgr.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ctl;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s surf: %s\n", ok ? "ok  " : "FAIL", what.c_str());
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
  std::vector<MouseDevice> plugged, typed, sticks;
  std::vector<MouseDevice> mice() override { return plugged; }
  std::vector<MouseDevice> keyboards() override { return typed; }
  std::vector<MouseDevice> gamepads() override { return sticks; }
  int owned = 0;
  bool padsRead = false, fingersRead = false;
  bool canOwnKeypad(const MouseDevice& d) override { return d.vendor == 0x1532; }
  void ownKeypad(const MouseDevice&, bool own) override { owned = own; }
  bool canPlayPads() override { return true; }
  void watchPads(bool on) override { padsRead = on; }
  bool canPlayFingers() override { return true; }
  void watchFingers(bool on) override { fingersRead = on; }
};
using Bytes = std::vector<uint8_t>;
}  // namespace

int surfacesAppChecks(const std::string& out) {
  std::error_code ec;
  fs::remove_all(out + "/surf", ec);
  fs::create_directories(out + "/surf");
  AppHost host;
  host.dir = out + "/surf";
  auto app = std::make_unique<AppCore>(host, 0, false);
  const int W = 1200, H = 800;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H));
  double now = 0;
  // a frame is 1/60 s, or longer when drawing took longer: the controllers live on the real clock, as the window does in the app
  auto drawn = std::chrono::steady_clock::now();
  auto frames = [&](int n) {
    for (int i = 0; i < n; ++i) {
      const auto real = std::chrono::steady_clock::now();
      now += std::max(1 / 60.0, std::chrono::duration<double>(real - drawn).count());
      drawn = real;
      if (!app->needsFrame(now)) continue;
      app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 16.7});
    }
  };
  auto wait = [&](int ms = 50) {  // surfaces go by the real clock (at most 30 a second)
    for (int i = 0; i < ms / 10; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); frames(1); }
  };
  auto shot = [&](const std::string& name) {
    SkFILEWStream f((out + "/" + name).c_str());
    SkPixmap pm;
    if (surf->makeImageSnapshot()->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  check(app->newSong("beat"), "a new song opens");
  frames(5);
  ui::ArrangeScreen* A = app->arrangement();
  song::Song* S = A->song();
  Hub& hub = app->controllers()->hub();
  auto vm = std::make_unique<VirtualMidi>();
  VirtualMidi& m = *vm;
  hub.setMidi(std::move(vm));
  auto plug = [&](const std::string& name) { m.plug({"in:" + name, name, "", true, false}, {"out:" + name, name, "", false, false}); wait(); };
  auto send = [&](const std::string& name, Bytes b) { m.inject("in:" + name, std::move(b)); };
  auto got = [&](const Bytes& b) { return std::any_of(m.sent.begin(), m.sent.end(), [&](auto& s) { return s.b == b; }); };
  // lights go out with a later tick of the real clock: waited for, 2 s at most (a slow machine missed a fixed 50 ms, 28 Dec 2026)
  auto said = [&](const std::function<bool()>& done) {
    for (int i = 0; i < 200 && !done(); ++i) wait(10);
    return done();
  };
  auto vol = [&](int t) { return A->knobNow("t:" + S->tracks[t].id + ":vol"); };
  auto pan = [&](int t) { return A->knobNow("t:" + S->tracks[t].id + ":pan"); };
  auto rest = [&] { frames(60); };
  auto undoSteps = [&] { return S->history().undoSteps().size(); };

  // ---- templates: a known keyboard works at once
  plug("MPK mini 3");
  check(hub.templates().inUse("MPK mini 3") == "mpkmini", "a known keyboard gets its template the first time it is plugged in");
  int drums = -1, other = -1;
  const auto ts = app->controllers()->hub().model().tracks();
  for (int i = 0; i < (int)ts.size(); ++i) if (ts[i].drum) drums = i; else if (ts[i].inst) other = i;
  A->selectTrack(other);
  frames(2);
  auto dev = hub.follow().device();
  check(dev.i >= 0 && !dev.ids.empty() && !dev.all[dev.i].track, "the knobs are on the selected track's device (" + dev.name() + ")");
  const std::string id0 = dev.ids[0];
  for (int v : {60, 30, 0, 90, 127, 80, 40}) send("MPK mini 3", {0xB0, 70, (uint8_t)v});
  check(std::fabs(A->knobNow(id0) - 40 / 127.) < .05, "knob 1 moves its first parameter");
  rest();
  A->selectTrack(drums);
  frames(2);
  check(hub.follow().device().ids != dev.ids, "another track: the knobs are on its device");
  auto notes = [&] { return midiwin::hub().ring.notes().size(); };
  const size_t n0 = notes();
  send("MPK mini 3", {0x99, 38, 100});
  send("MPK mini 3", {0x89, 38, 0});
  check(notes() == n0 + 1, "a pad plays the drum kit");
  send("MPK mini 3", {0xF0, 0x7F, 0x7F, 6, 2, 0xF7});
  check(A->playing(), "a keyboard's Play button (MMC) starts the song");
  send("MPK mini 3", {0xF0, 0x7F, 0x7F, 6, 1, 0xF7});
  check(!A->playing(), "and Stop stops it");

  // ---- any controller, set up by moving
  plug("Mystery Box");
  check(hub.maps().of("@dev:0") && hub.templates().inUse("Mystery Box").empty(), "an unknown one gets nothing by itself");
  auto* panel = static_cast<CtlPanel*>(app->controllers()->openWindow());
  hub.templates().guide("Mystery Box", "g88");
  frames(3);
  check(panel->guideLine() == "Setting up Mystery Box: move or press Knob 1 now (1 of 25)", "it asks for the first knob");
  shot("templates.png");
  for (int k = 0; k < 8; ++k)
    for (int v : {10, 20, 30}) send("Mystery Box", {0xB0, (uint8_t)(100 + k), (uint8_t)v});
  check(hub.templates().step() == 8, "each knob moved fills one place, however long it turns");
  for (int k = 0; k < 9; ++k) hub.templates().skip();
  send("Mystery Box", {0x90, 60, 100});
  hub.templates().finish(true);
  frames(2);
  check(hub.templates().inUse("Mystery Box") == "g88", "finished: its links are there");
  send("Mystery Box", {0x90, 60, 100});
  check(A->playing(), "its Play button plays");
  send("Mystery Box", {0x90, 60, 100});
  check(!A->playing(), "and stops");
  check(hub.templates().save("Mystery Box", "Mine") && hub.templates().all().back().slots.size() == 9, "saved as the user's own template");
  hub.templates().remove("Mystery Box");
  check(hub.templates().inUse("Mystery Box").empty(), "Remove takes its links away");
  hub.templates().apply("Mystery Box", hub.templates().all().back());
  check(hub.templates().inUse("Mystery Box") == hub.templates().all().back().id, "and the own template brings them back");

  // ---- Mackie Control
  const std::string X = "X-Touch INT";
  plug(X);
  wait();
  check(hub.surfaces("mcu") == 1, "a mixing surface known by its name works at once");
  hub.setSurface(X, false);
  wait();
  check(hub.surfaces("mcu") == 0, "Send values back off: it is a plain controller");
  m.sent.clear();
  wait();
  hub.setSurface(X, true);
  wait();
  check(hub.surfaces("mcu") == 1, "and on again: a Mackie Control");
  Mackie* mc = nullptr;
  for (auto& d : hub.devices())
    if (d->name == X) mc = static_cast<Mackie*>(d->s.get());
  check(mc && mc->line(0).rfind(S->tracks[0].name.substr(0, 6), 0) == 0, "its display shows the tracks: " + (mc ? mc->line(0) : ""));
  check(got({0x90, 42, 127}), "the Pan light is on");
  const size_t u0 = undoSteps();
  send(X, {0x90, 104, 127});  // the hand on fader 1
  for (int v : {40, 50, 60, 64}) send(X, {0xE0, 0, (uint8_t)v});
  m.sent.clear();
  wait();
  check(std::fabs(vol(0) - 64 * 128 / 16383.) < .001, "fader 1 moves the first track");
  check(std::none_of(m.sent.begin(), m.sent.end(), [](auto& s) { return s.b[0] == 0xE0; }), "the motor never pulls against the hand");
  send(X, {0x90, 104, 0});
  rest();
  check(undoSteps() == u0 + 1, "one move of a fader is one undo step");
  m.sent.clear();
  A->turnKnob("t:" + S->tracks[1].id + ":vol", 0.5);
  wait();
  check(got({0xE1, (uint8_t)(8192 & 127), 64}), "a change in the app moves the motor of fader 2");
  rest();
  const double p0 = pan(0);
  for (int i = 0; i < 10; ++i) send(X, {0xB0, 16, 1});
  check(std::fabs(pan(0) - p0 - .1) < .02, "knob 1 turns the pan");
  send(X, {0x90, 32, 127});
  check(std::fabs(pan(0) - .5) < 1e-6, "pressed: back to the middle");
  rest();
  send(X, {0x90, 17, 127});
  wait();
  check(S->tracks[1].mute && got({0x90, 17, 127}), "Mute 2 mutes the track and lights up");
  send(X, {0x90, 17, 127});
  send(X, {0x90, 24, 127});
  check(A->selTrack == 0, "Select 1 selects the track");
  send(X, {0x90, 43, 127});
  wait();
  check(got({0x90, 43, 127}), "Plug-in: the knobs go to the device");
  const auto pd = hub.follow().device();
  const double d0 = A->knobNow(pd.ids[0]);
  for (int i = 0; i < 20; ++i) send(X, {0xB0, 16, (uint8_t)(d0 > .5 ? 0x41 : 1)});
  check(std::fabs(std::fabs(A->knobNow(pd.ids[0]) - d0) - .2) < .06, "and knob 1 turns " + pd.name());
  rest();
  send(X, {0x90, 42, 127});
  A->locate(0);
  send(X, {0x90, 92, 127});
  check(std::fabs(A->cursor() - 4) < 1e-6, "Fast forward: the next bar");
  send(X, {0xB0, 60, 1});
  check(std::fabs(A->cursor() - 4.25) < 1e-6, "the wheel: a sixteenth on");
  send(X, {0x90, 91, 127});
  check(std::fabs(A->cursor() - 4) < 1e-6, "Rewind: the start of the bar");
  send(X, {0x90, 81, 127});
  frames(2);
  // the assignment row, Flip, function keys, automation, markers
  auto press = [&](uint8_t n) { send(X, {0x90, n, 127}); send(X, {0x90, n, 0}); };
  Model& Q = hub.model();
  if (Q.returns().empty()) S->addReturn(fm::Value(), -1);
  A->edited(true);
  frames(3);
  const std::string sd = "t:" + S->tracks[0].id + ":sd-" + (Q.returns().empty() ? "" : Q.returns()[0].first);
  m.sent.clear();
  press(41);
  const bool sendLit = said([&] { return got({0x90, 41, 127}) && got({0x90, 42, 0}); });
  check(hub.desk.knobs == "send" && sendLit, "Send: its light goes on, the Pan light off (knobs " + hub.desk.knobs + ", " +
                                             (got({0x90, 41, 127}) ? "Send lit, " : "Send dark, ") + std::to_string(m.sent.size()) + " messages)");
  const double s0 = Q.param(sd).norm;
  for (int i = 0; i < 10; ++i) send(X, {0xB0, 16, (uint8_t)(s0 > .5 ? 0x41 : 1)});
  check(std::fabs(std::fabs(Q.param(sd).norm - s0) - .1) < .03, "and knob 1 turns the first track's send");
  rest();
  press(50);
  send(X, {0x90, 104, 127});
  for (int v : {50, 60, 64}) send(X, {0xE0, 0, (uint8_t)v});
  const double v0 = vol(0);
  check(std::fabs(Q.param(sd).norm - 64 * 128 / 16383.) < .01, "Flip: fader 1 is the send");
  send(X, {0xB0, 47 - 31, 1});
  check(vol(0) > v0, "and knob 1 is the volume");
  press(47);  // the bank moves under the hand
  send(X, {0xE0, 0, 32});
  check(std::fabs(Q.param(sd).norm - 32 * 128 / 16383.) < .01, "a fader in the hand stays on its track when the bank moves");
  send(X, {0x90, 104, 0});
  press(46);
  press(50);
  press(42);
  rest();
  press(75);
  wait();
  check(Q.autoMode() == "Write" && got({0x90, 75, 127}) && got({0x90, 74, 0}), "Write: the automation mode, with its light");
  press(74);
  check(Q.autoMode() == "Read", "and Read");
  S->addSection("One", 0, 8);
  S->addSection("Two", 8, 8);
  A->edited(true);
  frames(2);
  m.sent.clear();
  press(55);
  wait();
  check(std::fabs(A->cursor() - Q.sections()[1].start) < 1e-6 && got({0x90, 55, 127}), "F2 goes to the second section and lights up");
  press(17);
  press(8);
  wait();
  check(S->tracks[0].solo && got({0x90, 115, 127}), "a solo lights the Solo sign");
  press(90);
  press(17);
  check(!S->tracks[0].solo, "one button takes every solo off");
  A->locate(0);
  press(53);
  press(101);
  send(X, {0xB0, 60, 1});
  check(std::fabs(A->cursor() - 1 / 32.) < 1e-6 && hub.desk.clock, "Scrub: fine steps of the wheel; SMPTE / Beats: the display shows time");
  press(101);
  press(53);
  press(52);
  wait();
  check(hub.desk.levels && mc->line(1).find_first_not_of(' ') != std::string::npos, "Name / Value: the levels under the names: " + mc->line(1));
  press(52);
  A->locate(0);
  hub.setOn(X, false);
  check(got({0x90, 24, 0}), "switched off: its lights go dark");

  // ---- HUI
  plug("Some Mixer");
  hub.setWorksAs("Some Mixer", "hui");
  wait();
  check(hub.surfaces("hui") == 1 && got({0x90, 0, 0}), "a device set to HUI gets the HUI's sign of life");
  send("Some Mixer", {0xB0, 0, 96});
  send("Some Mixer", {0xB0, 0x20, 0});
  check(std::fabs(vol(0) - 96 * 128 / 16383.) < .001, "HUI: fader 1 moves the first track");
  rest();
  const bool s2 = S->tracks[2].solo;
  send("Some Mixer", {0xB0, 0x0F, 2});
  send("Some Mixer", {0xB0, 0x2F, 0x43});
  check(S->tracks[2].solo != s2, "HUI: Solo 3");
  send("Some Mixer", {0xB0, 0x2F, 0x43});
  hub.setOn("Some Mixer", false);

  // ---- Launchpad
  plug("LPX MIDI");
  hub.setSurface("LPX MIDI", true);
  wait();
  check(got({0xF0, 0, 0x20, 0x29, 2, 0x0C, 0x0E, 1, 0xF7}), "a Launchpad X is put in programmer mode");
  Model& M = hub.model();
  std::vector<std::string> old;
  for (auto& t : S->tracks) for (auto& c : t.clips) old.push_back(c.id);
  if (!old.empty()) S->deleteClips(old);
  S->addSection("Verse", 0, 4);
  S->addMidiClip(1, 0, 4);
  A->edited(true);
  A->selectTrack(0);
  m.sent.clear();
  wait();
  const int colour = p1::colorOf(S->tracks[1].color & 0xffffff);
  check(got({0x90, 82, (uint8_t)colour}), "a clip lights its pad in the track's colour");
  send("LPX MIDI", {0x90, 82, 100});  // top row, second pad
  check(A->selTrack == 1, "the pad selects its track");
  wait();
  check(M.slot(1, 0) != Slot::Stopped && A->playing() && (got({0x90, 82, 21}) || got({0x92, 82, 3})), "and plays its part in Live: green, or white and pulsing while it waits");
  A->stop();
  frames(3);
  send("LPX MIDI", {0xB0, 89, 127});
  wait();
  check(A->playing() && M.slot(1, 0) != Slot::Stopped, "the button on the right starts the part");
  A->stop();
  frames(3);
  A->selectTrack(other);
  send("LPX MIDI", {0xB0, 96, 127});
  wait();
  const size_t n1 = notes();
  send("LPX MIDI", {0x90, 11, 90});
  wait();
  const bool lit = got({0x90, 11, 21});
  send("LPX MIDI", {0x80, 11, 0});
  check(notes() == n1 + 1 && lit, "Keys: the pads play notes in key and light up");
  hub.setOn("LPX MIDI", false);
  check(got({0xF0, 0, 0x20, 0x29, 2, 0x0C, 0x0E, 0, 0xF7}), "goodbye: back to its own mode");

  // ---- APC
  plug("APC40 mkII");
  hub.setSurface("APC40 mkII", true);
  wait();
  m.sent.clear();
  for (int v : {10, 40, 70, 100, 127, 100}) send("APC40 mkII", {0xB1, 7, (uint8_t)v});
  check(std::fabs(vol(1) - 100 / 127.) < .01, "APC40: fader 2 moves the second track once it has caught its level");
  rest();
  send("APC40 mkII", {0x92, 0x33, 127});
  check(A->selTrack == 2, "APC40: Track 3 selects it");
  const double bpm = M.bpm();
  send("APC40 mkII", {0xB0, 13, 1});
  check(std::fabs(M.bpm() - bpm - 1) < 1e-6, "APC40: the tempo knob");
  send("APC40 mkII", {0x90, 91, 127});
  check(A->playing(), "APC40: Play");
  send("APC40 mkII", {0x90, 92, 127});
  check(!A->playing(), "APC40: Stop");
  hub.setOn("APC40 mkII", false);
  frames(3);
  std::function<ui::View*(ui::View*)> edit = [&](ui::View* v) -> ui::View* {
    if (v->describe() == "Edit") return v;
    for (auto& k : v->children())
      if (ui::View* r = edit(k.get())) return r;
    return nullptr;
  };
  if (ui::View* b = edit(panel)) static_cast<ui::Button*>(b)->onClick();
  frames(5);
  check(panel->detailsOpen() && panel->winRect().bottom() <= 800, "the window fits the screen with everything open");
  shot("surfaces.png");

  // ---- everything connected, in one list (ctl/connected.h)
  app->ui().closeLayer(panel);
  frames(2);
  host.plugged = {{0x1532, 0x022b, "Razer Tartarus V2"}, {0x05ac, 0x0340, "Apple Internal Keyboard / Trackpad"}};
  host.typed = {{0x1532, 0x022b, "Razer Tartarus V2"}};
  host.sticks = {{0x054c, 0x0ce6, "DualSense Wireless Controller"}};
  auto list = std::make_unique<Connected>(*app);
  auto names = list->names();
  auto listed = [&](const std::string& n) { return std::count(names.begin(), names.end(), n); };
  check(listed("MPK mini 3") == 1 && listed("Computer keyboard") == 1 && listed("Razer Tartarus V2") == 1 &&
        listed("Apple Internal Keyboard / Trackpad") == 1 && listed("DualSense Wireless Controller") == 1,
        "keyboards, keypads, trackpad and game controllers are listed once each");
  auto knob1 = [&] { for (auto& x : hub.maps().all()) if (x.dev == "MPK mini 3" && x.type == 'c' && x.num == 70) return x.target; return std::string(); };
  check(list->choose("MPK mini 3", "Mixer levels") && knob1() == "@vol:0", "Mixer levels: the knobs turn track levels");
  list->wake(0);
  check(list->choose("MPK mini 3", "Live control") && hub.maps().of("@cmd:play"), "Live control: pads run the transport");
  list->wake(0);
  check(list->choose("MPK mini 3", "Keys only") && hub.templates().inUse("MPK mini 3").empty(), "Keys only: no knob links");
  list->wake(0);
  check(list->choose("MPK mini 3", "Instrument") && hub.maps().of("@dev:0") && hub.maps().of("@pad:0"), "and back to Instrument");
  list->wake(0);
  Playable& play = app->playable();
  using From = PlayFrom;
  check(play.layout(From::Keypad) == "keys" && !host.owned, "a keypad types until it is made its own");
  check(list->choose("Razer Tartarus V2", "Drum Pads") && host.owned == 1, "Drum Pads: the keypad's buttons are its own");
  app->playButton(From::Keypad, 15, true);
  app->playButton(From::Keypad, 0, true);
  check(play.held() == std::vector<int>({12, 0}), "key 16 is the first pad, key 01 the top row");
  app->playButton(From::Keypad, 15, false);
  app->playButton(From::Keypad, 0, false);
  check(play.held().empty(), "and they end when let go");
  list->wake(0);
  check(list->choose("Razer Tartarus V2", "As Keyboard") && !host.owned, "As Keyboard: it types again");
  list->wake(0);
  check(host.padsRead, "a game controller is read by itself");
  app->playButton(From::GamePad, 0, true);
  check(play.held() == std::vector<int>({0}), "its A button plays the first pad");
  app->keysLost();
  check(play.held().empty(), "nothing hangs when the window loses the keys");
  check(list->choose("DualSense Wireless Controller", "Off") && !host.padsRead, "and it can be off");
  app->playButton(From::GamePad, 0, true);
  check(play.held().empty(), "off is silent");
  list->wake(0);
  list->choose("DualSense Wireless Controller", "Drum Pads");
  list->wake(0);
  app->playFinger(1, 0.9f, 0.9f, true);
  check(play.held().empty() && !host.fingersRead, "a touch is silent until the finger pads are on");
  check(list->choose("Apple Internal Keyboard / Trackpad", "Finger Drum Pads") && host.fingersRead, "finger pads on");
  app->playFinger(1, 0.9f, 0.9f, true);
  check(play.held() == std::vector<int>({15}), "top right of the trackpad is the last pad");
  app->playFinger(1, 0.9f, 0.9f, false);
  app->key({true, false, Key::Escape, 0});
  check(!play.fingers() && !host.fingersRead, "Esc ends the finger pads");
  list->wake(0);
  for (const decks::Model& dm : decks::models()) {
    for (auto& r : deckLayouts(dm))
      if (decks::writeLayout(deckLayout(dm, r.id)).empty()) check(false, dm.id + ": empty layout " + r.id);
  }
  const decks::Model* mk2 = decks::model("sd-mk2");
  check(mk2 && deckLayouts(*mk2).size() == 3 && deckLayout(*mk2, "mix").at(0, 0) == decks::starter(*mk2).at(1, 0), "a Stream Deck: Tracks first puts that page in front");
  list.reset();

  auto* again = static_cast<CtlPanel*>(app->controllers()->openWindow());
  frames(5);
  check(again->winRect().bottom() <= 800, "the Controllers window with the list fits");
  shot("connected.png");
  return gFails;
}
