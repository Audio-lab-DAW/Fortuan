// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Live on the screen in the whole app (docs/native-ui/live-screen.md): the Live button, the row of parts, Hold, the
// view that goes to a part, the keys, the menus. On the test clock, with pictures at retina size.
//   fortuan_native_live_screen_test --out DIR [--theme NAME]     (exit 0 = every check passed)
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>

#include "arrange/arrange.h"
#include "arrange/clip_dials.h"
#include "arrange/live_row.h"
#include "arrange/live_signs.h"
#include "arrange/live_stage.h"
#include "arrange/sections.h"
#include "arrange/song_grid.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "frame/settings.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "pianoroll/piano_roll.h"
#include "platform/fontmgr.h"
#include "song/engine.h"
#include "song/env_layers.h"
#include "song/live_play.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void saveFileDialog(const std::string& s, std::function<void(std::string)> done) override { done(dir + "/" + fs::path(s).filename().string()); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

struct App {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  int drawn = 0;
  const int W = 1500, H = 1000;
  App(const std::string& o, const std::string& theme) : out(o) {
    host.dir = o + "/state";
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 0, false);
    if (!theme.empty()) app->frame().prefs.set("look.theme", frame::Json(theme));
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    settle(0.2);
    check(app->newSong(""), "a new song");
    app->showArrangement(true);
    app->showDevices(true);
    settle(0.4);
  }
  void frame() {
    now += 1 / 60.0;
    if (!app->needsFrame(now)) return;
    ++drawn;
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now);
    app->frameDone({2.0, -1, 1000 / 60.0});
  }
  void settle(double s = 0.3) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  void png(const std::string& n) {
    SkPixmap pm;
    SkFILEWStream f((out + "/" + n).c_str());
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  }
  song::Song* song() { return app->arrangement()->song(); }
  ui::ArrangeScreen* arr() { return app->arrangement(); }
  void ev(PointerEvent::Kind k, SkPoint p, int button = 0, int clicks = 1, uint32_t mods = 0) {
    app->pointer({k, p.x(), p.y(), button, clicks, mods});
    settle(0.05);
  }
  void click(SkPoint p, int button = 0, int times = 1) {
    ev(PointerEvent::Move, p);
    for (int k = 1; k <= times; ++k) { ev(PointerEvent::Down, p, button, k); ev(PointerEvent::Up, p, button, k); }
    settle(0.2);
  }
  void drag(SkPoint a, SkPoint b, uint32_t mods = 0, const std::string& pic = "", const std::function<void()>& held = nullptr) {
    ev(PointerEvent::Move, a, 0, 1, mods);
    ev(PointerEvent::Down, a, 0, 1, mods);
    for (int i = 1; i <= 12; ++i) ev(PointerEvent::Move, {a.x() + (b.x() - a.x()) * i / 12, a.y() + (b.y() - a.y()) * i / 12}, 0, 1, mods);
    ev(PointerEvent::Move, {b.x() + 1, b.y()}, 0, 1, mods);
    if (held) held();
    if (!pic.empty()) png(pic);
    ev(PointerEvent::Up, {b.x() + 1, b.y()}, 0, 1, mods);
    settle(0.3);
  }
  void key(Key k, uint32_t mods = 0) { app->key({true, false, k, mods}); app->key({false, false, k, mods}); settle(0.2); }
  ui::View* in(ui::View* v, const std::string& label) {
    if (v->hidden()) return nullptr;
    if (v->describe() == label) return v;
    for (auto& k : v->children()) if (ui::View* r = in(k.get(), label)) return r;
    return nullptr;
  }
  ui::View* find(const std::string& label) {
    auto L = app->ui().layers();
    for (size_t i = L.size(); i-- > 0;) if (ui::View* r = in(L[i], label)) return r;
    return nullptr;
  }
  void undo() { app->frame().cmds.run("edit.undo"); settle(0.2); }
  void redo() { app->frame().cmds.run("edit.redo"); settle(0.2); }
  void run(const std::string& id) { app->frame().cmds.run(id); settle(0.4); }
  song::LivePlay& live() { return arr()->livePlay(); }
  ui::LiveRow* row() { return arr()->liveRow(); }
  SkPoint part(int n) { const SkRect w = row()->winRect(), r = row()->partRect(n); return {w.left() + r.centerX(), w.top() + r.centerY()}; }
  SkPoint hold(int t) { const SkRect w = arr()->holdCol()->winRect(), r = arr()->holdCol()->holdRect(t); return {w.left() + r.centerX(), w.top() + r.centerY()}; }
  SkPoint spot(int track, double beat) {
    const SkRect w = arr()->timeline()->winRect();
    const auto& V = arr()->view();
    return {w.left() + (float)((beat - V.x0) * V.ppb), w.top() + arr()->rowTop(track) - V.y0 + 12};
  }
};
SkPoint mid(const SkRect& r) { return {r.centerX(), r.centerY()}; }
void app_scroll(App& a, ui::View* to, ui::View* win) {  // the wheel, until it stands near the top
  for (int i = 0; i < 60 && to->winRect().top() > win->winRect().top() + 120; ++i) {
    ScrollEvent e;
    e.x = win->winRect().centerX() + 60;
    e.y = win->winRect().centerY();
    e.dy = -30;
    a.app->scroll(e);
    a.settle(0.03);
  }
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "live-screen-out", theme;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[++i];
    else if (std::string(argv[i]) == "--theme") theme = argv[++i];
  }
  fs::create_directories(out);
  App a(out, theme);
  auto* A = a.arr();
  song::Song* S = a.song();
  auto& L = a.live();
  auto& P = a.app->frame().prefs;

  // ---- a song of four parts with clips on two tracks
  std::vector<int> inst;
  for (size_t i = 0; i < S->tracks.size(); ++i) if (S->tracks[i].kind == "midi" || S->tracks[i].kind == "inst") { A->selectTrack((int)i); a.run("track.duplicate"); break; }
  for (size_t i = 0; i < S->tracks.size(); ++i) if (S->tracks[i].kind == "midi" || S->tracks[i].kind == "inst") inst.push_back((int)i);
  check(inst.size() >= 2, "two instrument tracks");
  if (inst.size() < 2) return 1;
  for (int k = 0; k < 4; ++k)
    for (int j = 0; j < 2; ++j) {
      const std::string id = S->addMidiClip(inst[(size_t)j], k * 16, 16);
      std::vector<pr::Note> line(8);
      for (int i = 0; i < 8; ++i) { line[(size_t)i].s = i * 2; line[(size_t)i].l = 1.5f; line[(size_t)i].p = 40 + (i * 3 + k * 2 + j * 5) % 12; }
      S->setClipNotes(id, line, false);
    }
  const char* names[] = {"Intro", "Verse", "Drop", "Outro"};
  for (int k = 0; k < 4; ++k) S->addSection(names[k], k * 16, 16);
  A->edited(true);
  A->view().ppb = 14;
  A->view().x0 = 0;
  A->viewChanged();
  a.settle(0.4);
  auto id = [&](int n) { const auto o = S->partOrder(); return S->sections[(size_t)o[(size_t)n]].id; };

  // ---- off: nothing of it is there
  check(A->liveButton() && A->liveButton()->winRect().right() > A->findControl("transport.performance")->view->winRect().right() && A->findControl("transport.latency")->view->hidden(), "the Live button stands at the far right; Low latency has no button of its own");
  check(A->liveRow()->hidden() && A->liveRowH() == 0 && A->holdCol()->frame().width() == ui::ArrangeScreen::kHeadGap, "Live is off: no row, no Hold buttons");
  const float top0 = A->timeline()->winRect().top(), left0 = A->timeline()->winRect().left();
  a.png("off.png");

  // ---- on, from the button, while the song stands
  a.click(mid(A->liveButton()->winRect()));
  a.settle(0.4);
  ui::View* goLive = a.find("Go live");
  check(goLive && !L.on(), "a click on the button: the ready check, Live still off");
  a.png("ready.png");
  if (goLive) a.click(mid(goLive->winRect()));
  a.settle(0.4);
  check(L.on() && A->liveButton()->on() && !a.find("Go live"), "Go live: Live is on");
  check(A->liveRowH() == ui::LiveRow::high(A) && a.row()->count() == 4, "the row of parts is there, with four buttons");
  check(std::fabs(A->timeline()->winRect().top() - top0 - ui::LiveRow::high(A)) < 1 && std::fabs(A->timeline()->winRect().left() - left0 - ui::HoldCol::kW - A->clipDials()->wide()) < 1, "the arrangement made room for it: nothing is covered");
  check(L.part() == id(0), "the part at the playhead is the one");
  check(a.row()->under(0) == "4 bars", "a button says how long its part is: " + a.row()->under(0));
  a.settle(1);  // the big word is gone
  const int still = a.drawn;
  a.settle(1);
  check(a.drawn - still <= 2, "standing still it draws nothing (" + std::to_string(a.drawn - still) + " frames in a second)");

  // ---- playing: wait, take over, cancel
  a.click(a.part(1));
  a.settle(0.3);
  check(A->playing() && L.part() == id(1), "a click on a part while the song stands: it plays from its start");
  a.click(a.part(2));
  check(L.waiting() == id(2) && L.part() == id(1) && a.row()->under(2) == "next bar", "a click while it plays: the part waits for the next bar");
  a.ev(PointerEvent::Move, {700, 600});
  a.png("waiting.png");
  a.click(a.part(2));
  check(L.waiting().empty(), "a click on the waiting one: it stays where it is");
  a.click(a.part(2));
  a.settle(2.6);
  check(L.part() == id(2) && L.waiting().empty(), "on the bar it has taken over");

  // ---- keys
  a.key(Key::Num1);
  check(L.waiting() == id(0) || L.part() == id(0), "key 1: the first part");
  a.key(Key::Num9);
  check(L.on(), "key 9: there is no such part, nothing breaks");
  a.settle(2.6);
  check(L.part() == id(0), "the first part plays");
  a.key(Key::L, kShift);
  check(!L.on(), "Shift+L: Live is off");
  a.settle(0.5);
  check(A->liveRowH() == 0 && A->liveRow()->hidden() && A->playing(), "the row is gone, the song plays on");
  a.key(Key::L, kShift);
  a.settle(0.4);
  check(L.on() && A->liveRowH() == ui::LiveRow::high(A), "Shift+L: on again");

  // ---- hold
  a.click(a.hold(inst[0]));
  const std::string track = S->tracks[(size_t)inst[0]].id;
  check(L.held(track), "Hold on a track");
  const std::string stays = L.heldPart(track);
  a.click(a.part(3));
  a.settle(2.6);
  double x = 0, y = 0;
  check(L.part() == id(3) && L.heldPart(track) == stays, "the others go on, the held track stays in its part");
  check(A->liveSpanOf(inst[0], x, y) && x < 48 && A->liveSpanOf(inst[1], x, y) && x == 48, "each has the light where it plays");
  double beat = -1;
  check(L.heldBeat(track, beat) && beat < 48, "and its own playhead");
  a.ev(PointerEvent::Move, {700, 600});
  a.png("held.png");
  a.click(a.hold(inst[0]));
  check(!L.held(track), "a click on it: let go");

  // ---- a new part, and into the song
  a.click({a.row()->winRect().left() + a.row()->plusRect().centerX(), a.row()->winRect().top() + a.row()->plusRect().centerY()});
  ui::View* eight = a.find("8 bars");
  check(eight != nullptr, "plus: a menu of lengths");
  a.png("plus.png");
  if (eight) a.click(mid(eight->winRect()));
  check(S->sections.size() == 5 && a.row()->count() == 5 && S->sections[(size_t)S->partOrder()[4]].side, "a new part beside the song has a button");
  check(a.row()->under(4) == "8 bars", "of 8 bars: " + a.row()->under(4));
  const std::string made = id(4);
  a.drag(a.part(4), {A->timeline()->winRect().left() + (float)((32 - A->view().x0) * A->view().ppb), A->timeline()->winRect().top() + 60}, 0, "drag-in.png");
  const int in = S->partById(made);
  check(in >= 0 && !S->sections[(size_t)in].side && S->sections[(size_t)in].start == 32, "dragged down into the song it is there, at bar 9");
  a.undo();
  check(S->sections[(size_t)S->partById(made)].side, "undo: beside the song again");
  check(S->setPartLength(S->partById(made), 16) && S->sections[(size_t)S->partById(made)].len == 16, "its length can be changed");
  A->edited(true);

  // ---- a part's menu: a rule
  a.click(a.part(1), 1);
  ui::View* twice = a.find("2 times");
  check(twice != nullptr, "right-click on a part: how often it plays");
  a.png("part-menu.png");
  if (twice) a.click(mid(twice->winRect()));
  check(S->sections[(size_t)S->partById(id(1))].times == 2, "two times, then the next part");
  a.click(a.part(0));
  a.settle(2.6);
  a.click(a.part(1));
  a.settle(2.6);
  check(a.row()->under(1).find(" of 2") != std::string::npos, "its button counts: " + a.row()->under(1));

  // ---- the view goes to the part
  const double x0 = A->view().x0, ppb = A->view().ppb;
  P.set("live.zoom", frame::Json(true));
  a.settle(0.6);
  double pa = L.partStart(), pb = L.partEnd();
  const double seen = A->timelineWidth() / A->view().ppb;
  check(A->view().x0 <= pa && A->view().x0 + seen >= pb && seen < (pb - pa) * 1.2, "Zoom to the playing part: it fills the view");
  a.png("zoomed.png");
  P.set("live.zoom", frame::Json(false));
  a.settle(0.6);
  check(std::fabs(A->view().x0 - x0) < 1e-6 && std::fabs(A->view().ppb - ppb) < 1e-6, "switched off: the view is as it was");

  // ---- Low latency goes with it
  const int was = A->latency;
  P.set("live.lowLatency", frame::Json(false));
  A->setLatency(0);
  check(!A->latencyActive(), "Low latency is off");
  P.set("live.lowLatency", frame::Json(true));
  a.settle(0.2);
  check(A->latencyActive(), "with the setting it is on while Live is");
    check(!A->clipsBare(), "and the clips keep their notes and waves");
  a.run("live.on");
  check(!L.on() && !A->latencyActive(), "and off with it");
  check(P.isDefault("live.lowLatency"), "that is how it comes (Ilja, 28 Dec 2026)");
  A->setLatency(was);

  // ---- the arrow on a part's name
  A->stop();
  a.settle(0.3);
  A->setSectionRow(true);
  a.settle(0.3);
  auto* SR = A->sectionRow;
  const int verse = S->partById(id(1));
  const SkRect sw = SR->winRect(), sr = SR->sectionRect(verse);
  a.ev(PointerEvent::Move, {sw.left() + sr.centerX(), sw.top() + sr.centerY()});
  const SkRect go = SR->playMark(verse);
  check(!go.isEmpty(), "a part's name under the pointer has an arrow");
  a.png("arrow.png");
  a.click({sw.left() + go.centerX(), sw.top() + go.centerY()});
  a.settle(0.3);
  check(L.on() && A->playing() && L.part() == id(1), "a click on it: Live from that part");
  A->setSectionRow(false);
  a.settle(0.3);
  const int other = S->sectionAt(52);
  const SkRect tw = SR->winRect(), t = SR->sectionRect(other);
  check(SR->strip(), "the row closed: the parts are a strip under the ruler");
  a.ev(PointerEvent::Move, {tw.left() + t.centerX(), tw.top() + t.centerY()});
  a.settle(0.1);
  const SkRect tag = SR->playMark(other);
  a.png("ruler-name.png");
  a.click({tw.left() + tag.centerX(), tw.top() + tag.centerY()});
  check(!tag.isEmpty() && L.waiting() == S->sections[(size_t)other].id, "the arrow on its tab: the part waits");

  // ---- the signs that it is on (live_signs.h)
  {
    auto* E = A->liveSigns();
    auto* Q = A->livePlate();
    a.run("live.on");
    A->stop();
    a.settle(0.4);
    const std::string theme0 = a.app->ui().theme().id;
    check(!L.on() && Q->hidden() && E->hidden() && theme0 != "stage" && !ui::songGridStage, "off: no sign, no edge, your theme, your grid");
    a.png("signs-off.png");
    a.app->frame().cmds.run("live.on");
    a.settle(0.25);
    check(E->wordShows() && E->drawn() > 0 && E->drawn() < 1 && !Q->hidden(), "switched on: the big word, the edge and the sign come in together");
    a.png("signs-on-1.png");
    a.settle(1.2);
    check(!E->wordShows() && E->drawn() == 1, "a second later the word is gone and the edge stands");
    check(a.app->ui().theme().id == theme0 && a.app->ui().theme().pure, "Live keeps your own theme, its colours pure");
    check(E->bar().width() == (float)a.W && E->bar().top() == 0 && E->bar().height() >= 6, "a bar along the top, over the whole width");
    check(ui::songGridStage, "the grid lines are clear");
    {  // 40 points a beat: the second beat has no line, the second bar has a clear one
      auto s = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(400, 1));
      s->getCanvas()->clear(SK_ColorBLACK);
      ui::paintSongGrid(s->getCanvas(), nullptr, 0, 40, 0, 10, 0, 1, 1);
      SkBitmap b;
      b.allocPixels(s->imageInfo());
      s->readPixels(b, 0, 0);
      check(b.getColor(40, 0) == b.getColor(39, 0), "on stage: no line on a beat");
      check(SkColorGetR(b.getColor(160, 0)) > SkColorGetR(b.getColor(159, 0)) + 60, "on stage: a clear line on a bar");
    }
    check(!Q->lit() && A->liveSays() == "ready", "the song stands: a hollow sign, \"ready\"");
    check(std::fabs(Q->winRect().left() + Q->plate().centerX() - a.W / 2.f) < 2, "the sign stands in the middle of the top row");
    a.png("signs-ready.png");
    a.click(a.part(1));
    a.settle(1.5);
    const float at = E->around();
    a.settle(1);
    check(Q->lit() && E->around() > at, "playing: the sign is lit, the bar fills with the part");
    check(E->marks() > 1, "a mark at each bar of the part: " + std::to_string(E->marks()));
    check(A->liveSays().find("Verse, ") == 0 && A->liveSays().find(" left") != std::string::npos, "it says what plays: " + A->liveSays());
    int lamp = Q->beatLit(), turns = 0;
    bool order = Q->lamps() == 4 && lamp >= 0;
    for (int i = 0; i < 130; ++i) {
      a.settle(1 / 60.0);
      if (Q->beatLit() == lamp) continue;
      order = order && Q->beatLit() == (lamp + 1) % 4;
      lamp = Q->beatLit();
      ++turns;
    }
    check(order && turns >= 3, "four lamps beside the sign take turns on the beat");
    P.set("live.beat", frame::Json(false));
    a.settle(0.1);
    check(Q->lamps() == 0, "Beat lamps off: they are gone");
    P.set("live.beat", frame::Json(true));
    a.settle(0.1);
    a.ev(PointerEvent::Move, {700, 600});
    a.png("signs-playing.png");
    L.setWhen("end");
    a.click(a.part(2));
    float least = 1, most = 0;
    for (int i = 0; i < 40; ++i) { a.settle(1 / 60.0); least = std::min(least, Q->light()); most = std::max(most, Q->light()); }
    check(least < 0.6f && most > 0.8f, "a part waits: the sign blinks on the beat");
    check(A->liveSays().find("Drop in ") == 0, "and the countdown runs: " + A->liveSays());
    a.png("signs-waiting.png");
    // in a window the frame follows the round corners; full screen has the bar alone (corner 0, as above)
    E->corner = 16;
    a.app->ui().root()->invalidate();
    a.settle(0.2);
    a.png("signs-window.png");
    E->corner = 0;
    P.set("live.stepBack", frame::Json(true));
    a.settle(0.3);
    // the tools a step back, and forward again under the pointer
    check(!E->back.empty() && E->back[0]->alpha < 0.8f, "building tools stand back");
    for (ui::View* v : E->back) if (!v->hidden() && v->winRect().width() > 20) { a.ev(PointerEvent::Move, mid(v->winRect())); check(v->alpha == 1, "under the pointer they come forward"); break; }
    a.ev(PointerEvent::Move, {700, 600});
    // the other windows
    a.run("view.mixer");
    a.settle(0.5);
    a.png("signs-mixer.png");
    a.run("view.mixer");
    A->openPianoRoll(S->tracks[(size_t)inst[0]].clips.front().id);
    A->pianoRoll()->setHost(false);
    a.settle(0.6);
    check(A->pianoRoll()->winTab() && a.in(A->pianoRoll()->winTab(), "Live"), "the Notes window's title says it too");
    check(A->pianoRoll()->winRect().top() >= a.row()->winRect().bottom() - 1, "and the window leaves the parts free");
    a.png("signs-notes.png");
    A->pianoRoll()->close();
    a.settle(0.3);
    ui::View* set = frame::openSettings(a.app->ui(), P, [&](const std::string& id) { a.app->frame().cmds.run(id); }, "live");
    a.settle(0.6);
    if (ui::View* h = a.in(set, "How Live shows")) { a.ev(PointerEvent::Move, mid(set->winRect())); app_scroll(a, h, set); }
    a.png("signs-settings.png");
    a.app->ui().closeLayer(set);
    a.settle(0.2);
    // the ways of the edge
    for (const char* e : {"low", "runs", "line", "corners", "top", "none"}) {
      P.set("live.edge", frame::Json(e));
      a.settle(0.2);
      a.png(std::string("signs-edge-") + e + ".png");
    }
    P.set("live.edge", frame::Json("bar"));
    P.set("live.edgeThick", frame::Json(true));
    a.settle(0.2);
    a.png("signs-thick.png");
    P.set("live.edgeThick", frame::Json(false));
    // all of the look off
    for (const char* e : {"live.black", "live.bigParts", "live.stepBack"}) P.set(e, frame::Json(false));
    a.settle(0.4);
    check(a.app->ui().theme().id == theme0 && A->liveRowH() == 44 && E->back[0]->alpha == 1, "every part of the look can be switched off");
    a.png("signs-plain.png");
    for (const char* e : {"live.black", "live.bigParts", "live.stepBack"}) P.set(e, frame::Json(true));
    a.settle(0.4);
    check(a.app->ui().theme().id == a.app->frame().stageTheme() && A->liveRowH() > 50, "and on again");
    P.set("look.theme", frame::Json(theme0 == "light" ? "dark" : "light"));
    a.settle(0.2);
    check(a.app->ui().theme().id != theme0, "a theme picked while Live is on shows");
    P.set("live.ground", frame::Json("black"));
    a.settle(0.3);
    P.set("live.ground", frame::Json("same"));
    P.set("look.theme", frame::Json(theme0));
    a.run("live.on");
    a.settle(0.3);
    check(Q->hidden() && E->hidden() && a.app->ui().theme().id == theme0 && E->back[0]->alpha == 1, "off again: all of it is gone");
    a.run("live.on");
    L.setWhen("bar");
    A->play(0);
    a.settle(0.4);
  }

  // ---- the stage look (Ilja's picks of 30 Dec 2026)
  {
    L.setWhen("end");
    a.key(Key::Num1);
    a.settle(2.6);
    A->selectTrack(inst[1]);
    const std::string held = S->tracks[(size_t)inst[0]].id;
    if (!L.held(held)) L.hold(held, true);
    a.click(a.part(2));
    a.ev(PointerEvent::Move, {700, 600});
    a.settle(0.4);
    check(ui::stageLook.tracks && ui::stageLook.clips && ui::stageLook.parts, "the stage look is on with Live");
    check(A->headers()->volRect(inst[0]).left() < -100 && A->headers()->buttonRect(inst[0], 0).width() >= 28, "a track: large Mute and Solo, no volume box");
    check(A->stageBars() > 0 && !A->stageNext().empty(), "a countdown in bars: " + std::to_string(A->stageBars()) + ", then " + A->stageNext());
    a.png("stage-dark.png");
    const SkRect m = A->headers()->buttonRect(inst[1], 0), hw = A->headers()->winRect();
    a.click({hw.left() + m.centerX(), hw.top() + m.centerY()});
    check(S->tracks[(size_t)inst[1]].mute, "the large M mutes");
    a.png("stage-muted.png");
    a.app->ui().notify("Sound card is gone. Fortuan goes on with the speakers.", 2);
    a.settle(0.6);
    check(a.find("Big notice") != nullptr, "trouble shows large, in the middle");
    a.png("stage-warning.png");
    if (ui::View* n = a.find("Big notice")) a.click(mid(n->winRect()));
    a.settle(0.6);
    check(a.find("Big notice") == nullptr, "one press takes it away");
    for (const char* mode : {"light", "amber"}) {
      P.set("live.light", frame::Json(mode));
      a.settle(0.5);
      check(a.app->ui().theme().id == a.app->frame().stageTheme() && a.app->ui().theme().light == (std::string(mode) == "light"), std::string(mode) + " mode");
      a.png(std::string("stage-") + mode + ".png");
    }
    P.set("live.light", frame::Json("dark"));
    a.run("live.stage");
    a.settle(0.5);
    a.png("stage-window.png");
    if (ui::LiveStage* w = static_cast<ui::LiveStage*>(A->stageWin)) w->close();
    for (const char* e : {"live.countdown", "live.partSigns", "live.clips", "live.tracks", "live.lines", "live.dials", "live.warn"}) P.set(e, frame::Json(false));
    a.settle(0.4);
    check(!ui::stageLook.tracks && !ui::stageLook.clips && A->headers()->volRect(inst[0]).left() >= 0, "every part of it can be switched off");
    a.png("stage-off.png");
    for (const char* e : {"live.countdown", "live.partSigns", "live.clips", "live.tracks", "live.lines", "live.dials", "live.warn"}) P.set(e, frame::Json(true));
    L.releaseAll();
    L.setWhen("bar");
    a.settle(0.4);
  }

  // ---- the clip dials (docs/native-ui/live-clip-dials.md): every clip has its own four, beside its track's Hold button
  {
    a.key(Key::Num1);
    A->stop();
    A->locate(1);
    a.settle(0.8);
    ui::ClipDials* D = A->clipDials();
    const int t0 = inst[0], t1 = inst[1];
    auto row = [&](int t) -> const ui::ClipDials::Row& { return D->rows()[(size_t)t]; };
    auto clipOf = [&](int t, int k) { for (const song::Clip& c : S->tracks[(size_t)t].clips) if (std::fabs(c.start - k * 16) < 1e-6) return c.id; return std::string(); };
    check(!D->hidden() && D->winRect().left() >= A->holdCol()->winRect().right() - 1 && D->winRect().right() <= A->timeline()->winRect().left() + 1, "the clip dials stand between Hold and the tracks");
    check(row(t0).clip == clipOf(t0, 0) && row(t0).dials.size() == 4 && row(t0).pids[3] == "t:" + S->tracks[(size_t)t0].id + ":vol", "the playing clip shows four dials, the last one its level: " + row(t0).pids[3]);
    std::printf("     standard: %s | %s | %s\n", row(t0).pids[0].c_str(), row(t0).pids[1].c_str(), row(t0).pids[2].c_str());
    a.png("dials.png");
    const float x0 = row(t0).dials[0]->winRect().left();
    // its own dials for the second clip only
    const std::string c0 = clipOf(t0, 0), c1 = clipOf(t0, 1), pan = "t:" + S->tracks[(size_t)t0].id + ":pan";
    const std::vector<std::string> std_ = row(t0).pids;
    check(D->setDial(c1, 0, pan) && D->dialsOf(t0, c1)[0] == pan && D->dialsOf(t0, c0) == std_, "a dial chosen for one clip is that clip's alone");
    A->locate(17);
    a.settle(0.4);
    check(row(t0).clip == c1 && row(t0).pids[0] == pan && row(t0).dials[0]->winRect().left() == x0, "the next clip plays: its own dials, in the same place");
    a.undo();
    check(D->dialsOf(t0, c1) == std_ && row(t0).pids == std_, "undo takes the choice back");
    a.redo();
    check(row(t0).pids[0] == pan, "redo brings it again");
    // a turn moves the knob
    const SkPoint p = {row(t0).dials[0]->winRect().centerX(), row(t0).dials[0]->winRect().top() + 14};
    const double was = A->knobNow(pan);
    a.drag(p, {p.x(), p.y() - 40}, 0, "dials-turn.png");
    a.settle(0.4);
    check(A->knobNow(pan) > was + 0.05, "a turn moves the knob: " + std::to_string(was) + " to " + std::to_string(A->knobNow(pan)));
    // the list
    const size_t lay = a.app->ui().layers().size();
    a.click(p, 1);
    check(a.app->ui().layers().size() > lay, "a right-click opens the list of knobs");
    a.png("dials-menu.png");
    a.key(Key::Escape);
    // envelopes beside the dials, dragged onto the other track's clip
    song::EnvLayer l;
    l.id = song::newLayerId();
    l.s = 0;
    l.e = 16;
    l.z = 1;
    l.pts = {{0, 0.1}, {8, 0.9}, {16, 0.3}};
    check(S->setEnvLayers({{c1, "vol", {l}}}, "Envelope"), "a clip gets an envelope");
    A->envelopesChanged();
    a.settle(0.4);
    check(row(t0).envs.size() == 1 && std::fabs(D->bounds().width() - D->wide()) < 1, "it stands beside the dials, and they made room for it");
    a.png("dials-env.png");
    auto tile = [&](int t) { const SkRect w = D->plane()->winRect(), q = D->envRect(row(t), 0); return SkPoint{w.left() + q.centerX(), w.top() + q.centerY()}; };
    const SkRect to = D->card(row(t1));
    const std::string d1 = row(t1).clip;
    const SkPoint from = tile(t0), dest = {from.x(), D->plane()->winRect().top() + to.centerY()};
    a.drag(from, dest, kAlt, "dials-env-drag.png");
    int q, r;
    auto has = [&](const std::string& c) { return S->findClip(c, q, r) && S->tracks[(size_t)q].clips[(size_t)r].envL.count("vol") && !S->tracks[(size_t)q].clips[(size_t)r].envL.at("vol").empty(); };
    check(has(c1) && has(d1), "with Alt it is copied to the clip that plays on the other track");
    a.undo();
    check(has(c1) && !has(d1), "one undo step");
    a.drag(from, dest);
    check(!has(c1) && has(d1), "without Alt it moves");
    a.undo();
    // saved with the song, and one switch takes them away
    check(S->clipValue(c1).get("dials").isArr() && S->clipValue(c1).get("dials").size() == 4, "the four are kept with the clip in the file");
    a.settle(4);  // the notices of the undo steps are gone
    const int n0 = a.drawn;
    a.settle(1);
    check(a.drawn - n0 <= 2, "standing still they draw nothing (" + std::to_string(a.drawn - n0) + " frames in a second)");
    A->view().y0 += 30;
    A->viewChanged();
    a.settle(0.1);
    check(std::fabs(row(t0).dials[0]->winRect().centerY() - A->headers()->winRect().top() - (A->rowTop(t0) + A->rowHeight(t0) / 2 - A->view().y0)) < 12, "a scroll takes them along");
    a.png("dials-scroll.png");
    A->view().y0 -= 30;
    A->viewChanged();
    const float w1 = A->timeline()->bounds().width();
    P.set("live.clipDials", frame::Json(false));
    a.settle(0.3);
    check(D->hidden() && A->timeline()->bounds().width() > w1 + 100, "Settings: off, and the tracks have the room");
    P.set("live.clipDials", frame::Json(true));
    a.settle(0.3);
    check(!D->hidden() && std::fabs(A->timeline()->bounds().width() - w1) < 1, "and on again");
    a.key(Key::Num1);
    A->play(0);
    a.settle(0.4);
  }

  // ---- many parts in a narrow window: the row scrolls, the playing one is in sight
  for (int k = 0; k < 14; ++k) a.app->frame().cmds.run("live.new.4");
  a.settle(0.4);
  a.key(Key::Num1);
  a.settle(2.6);
  check(a.row()->count() == 19 && a.row()->partRect(0).left() >= 0, "many parts: the playing one is in sight");
  check(a.row()->plusRect().right() <= a.row()->bounds().width(), "and the plus is too");
  a.png("many.png");

  // ---- the frames of a second of playing: the row is not painted again for its line
  A->stop();
  a.settle(0.3);
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
