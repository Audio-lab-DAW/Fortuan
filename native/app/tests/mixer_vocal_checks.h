// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a Vocal in the Mixer, checked on the open Mixer with the test song and a Vocal track added to it (included by
// mixer_test.cpp, --only vocal): "Singers" on its channel, the quick settings it opens (dials, chips, Edit voice), the same in the
// Stage view's panel, and its singers in the room, one stage with the Vocal window.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include "cmds/more_commands.h"
#include "mixer/stage.h"
#include "mixer_compare_checks.h"
#include "song/vocals.h"
#include "vocal/parts.h"
#include "vocal/window.h"

namespace fn {

inline void mixerVocalChecks(MixRig& R) {
  using MP = ui::MixerPanel;
  using MS = ui::MixerStrip;
  using SP = ui::StagePane;
  using VQ = ui::VocalQuick;
  namespace sv = song::vocals;
  AppCore& app = R.app;
  ui::ArrangeScreen* A = R.A;
  MP* M = R.M;
  song::Song* S = R.S;
  auto check = R.check;
  auto num = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.3f", v); return std::string(b); };
  auto undos = [&] { return S->history().undoSteps().size(); };
  auto undoTo = [&](size_t n) { while (undos() > n && S->undo()) {} A->edited(true); R.settle(0.3); };
  const ui::MixerOpts keep = M->opts;
  const float width0 = M->savedWidth(), height0 = M->panelHeight();
  const SkPoint place0 = M->place();
  if (A->playing()) app.key({true, false, Key::Space, 0});
  const_cast<fm::Store&>(S->history()).setLimits(256u << 20, 0);
  M->openSection(-1, MP::kSecNone);
  M->opts = ui::MixerOpts();
  M->optsChanged();
  M->setPlace(10, 40, 0, 700);
  R.settle(0.3);
  const size_t undo0 = undos();
  int tiles = 0;
  for (MS* s : M->strips()) tiles += !s->singersRect().isEmpty();
  check(tiles == 0, "a song without a Vocal has no Singers in the Mixer");

  const int v = cmds::addInstrumentTrack(app, "thrt", "Add a Vocal track");
  check(v >= 0, "a Vocal track");
  if (v < 0) return;
  sv::setCrew(*S, v, sv::crewNamed(false, "Pop chorus"));
  A->edited(true);
  R.settle(0.4);
  const std::string id = S->tracks[(size_t)v].id;
  auto crew = [&] { return sv::crew(S->trackValue(v)); };
  auto inst = [&](const char* k, double d) { const fm::Value x = S->trackValue(v).get("inst").get(k); return x.isNum() ? x.num() : d; };
  auto strip = [&] { return M->strips()[(size_t)v]; };
  auto at = [](ui::View* w, const SkRect& r) { const SkRect o = w->winRect(); return SkPoint{o.left() + r.centerX() * w->winScale(), o.top() + r.centerY() * w->winScale()}; };
  auto drag = [&](SkPoint a, float dx, float dy) { R.drag(a.x(), a.y(), a.x() + dx, a.y() + dy, 10); R.settle(0.1); };

  // ------------------------------------------------------------------------------------------ the Console
  tiles = 0;
  for (MS* s : M->strips()) tiles += !s->singersRect().isEmpty();
  M->selectOnly(v);
  M->showStrips(v, v);
  R.settle(0.2);
  check(tiles == 1 && !strip()->singersRect().isEmpty() && strip()->hit({strip()->singersRect().centerX(), strip()->singersRect().centerY()}).part == MS::Singers, "only the Vocal has \"Singers 6\", under its instrument");
  R.shot("vocal-1-tile");
  { const SkPoint p = at(strip(), strip()->singersRect()); R.click(p.x(), p.y(), 1, 0); }
  R.settle(0.8);
  check(M->openTrack() == v && M->openSec() == MP::kSecVocal && strip()->voice().shown() && strip()->stripW() >= 134, "a click opens the channel at them");
  check(strip()->winRect().right() <= M->master()->winRect().left() + 1, "the last channel opens in full view, not under the Master");
  {
    const VQ& q = strip()->voice();
    bool in = true;
    for (const SkRect& r : q.dials) in = in && !r.isEmpty() && strip()->moreRect().contains(r);
    for (const SkRect& r : q.chips) in = in && strip()->moreRect().contains(r);
    check(in && q.chips.size() == 6 && strip()->moreRect().contains(q.edit), "six dials, a chip for each singer and Edit voice, all inside the box");
    check(strip()->meterView()->frame().top() >= strip()->moreRect().bottom() && strip()->meterView()->frame().height() >= 60, "the level keeps its room (" + num(strip()->meterView()->frame().height()) + ")");
  }
  R.shot("vocal-2-open");
  static const char* const kKey[6] = {"vlead", "vdbl", "vhar", "width", "vdist", "vess"};
  static const double kRest[6] = {100, 100, 100, 70, 0, 100};
  for (int k = 0; k < 6; ++k) {
    if (k == 5) sv::setAlgorithm(*S, v, "sketch"), A->edited(true), R.settle(0.3);  // S sounds: the Robot effect's only
    const size_t u = undos();
    drag(at(strip(), strip()->voice().dials[k]), 0, k == 4 ? -40 : 40);
    const double to = inst(kKey[k], kRest[k]);
    check((k == 4 ? to > kRest[k] + 5 : to < kRest[k] - 5) && undos() == u + 1, std::string("a dial turns ") + kKey[k] + " to " + num(to) + ", one step");
    if (k < 5) undoTo(u);
    check(k == 5 || inst(kKey[k], kRest[k]) == kRest[k], "and one undo turns it back");
  }
  sv::setAlgorithm(*S, v, "soulx"), A->edited(true), R.settle(0.3);
  {  // held: it says the percent
    const SkPoint p = at(strip(), strip()->voice().dials[0]);
    app.pointer({PointerEvent::Move, p.x(), p.y()});
    app.pointer({PointerEvent::Down, p.x(), p.y(), 0, 1, 0});
    app.pointer({PointerEvent::Move, p.x(), p.y() + 35, 0, 1, 0});
    R.settle(0.1);
    R.shot("vocal-3-held");
    app.pointer({PointerEvent::Up, p.x(), p.y() + 35, 0, 1, 0});
    R.settle(0.1);
    R.click(p.x(), p.y(), 2, 0);
    R.settle(0.1);
    check(inst("vlead", 100) == 100, "a double-click puts it back");
  }
  {
    const size_t u = undos();
    const SkPoint p = at(strip(), strip()->voice().chips[2]);
    R.click(p.x(), p.y(), 1, 0);
    R.settle(0.2);
    check(crew()[2].off && !crew()[1].off && undos() == u + 1, "a click on a chip silences that singer, one step");
    app.pointer({PointerEvent::Move, 5, 5});
    R.settle(0.1);
    check(R.redrawDiff() == 0, "what was drawn on the way is what a full redraw draws");
    R.shot("vocal-4-silent");
    R.click(p.x(), p.y(), 1, 0);
    R.settle(0.2);
    check(!crew()[2].off, "another one lets it sing again");
    undoTo(u);
  }
  {  // a low Mixer: less of it, the level stays
    M->setPlace(10, 40, 0, 330);
    R.settle(0.3);
    M->openSection(v, MP::kSecVocal);
    if (M->openTrack() != v) M->openSection(v, MP::kSecVocal);
    R.settle(0.3);
    check(strip()->voice().shown() && strip()->meterView()->frame().top() >= strip()->moreRect().bottom() && strip()->meterView()->frame().height() >= 50, "in a low Mixer some of it is left out and the level stays (" + num(strip()->meterView()->frame().height()) + ")");
    R.shot("vocal-5-low");
    M->setPlace(10, 40, 0, 700);
    R.settle(0.3);
  }
  {
    const std::vector<sv::Singer> was = crew();
    std::vector<sv::Singer> many = sv::crewNamed(false, "Choir");
    many.push_back({20, "spot", "", .2, .1});
    many.push_back({21, "adl", "", -.2, .1});
    sv::setCrew(*S, v, many);
    A->edited(true);
    R.settle(0.3);
    check(strip()->voice().chips.size() == 10, "ten singers have ten chips");
    R.shot("vocal-6-ten");
    sv::setCrew(*S, v, was);
    A->edited(true);
    R.settle(0.2);
  }
  // ------------------------------------------------------------------------------------------ the Vocal window from there
  ui::View* win = nullptr;
  auto find = [&](auto&& self, ui::View* w, const std::string& n) -> ui::View* {
    if (w->describe() == n) return w;
    for (auto& k : w->children()) if (ui::View* f = self(self, k.get(), n)) return f;
    return nullptr;
  };
  auto closeWin = [&] { if (win && app.ui().hasLayer(win)) app.ui().closeLayer(win); win = nullptr; R.settle(0.2); };
  { const SkPoint p = at(strip(), strip()->voice().edit); R.click(p.x(), p.y(), 1, 0); }
  R.settle(0.3);
  win = app.ui().topLayer();
  check(win && win->describe() == "Vocal window", "Edit voice opens the Vocal window");
  closeWin();

  // ------------------------------------------------------------------------------------------ the Stage view
  M->setView(ui::MixerOpts::kStage);
  R.settle(0.4);
  M->selectOnly(v);
  R.settle(0.2);
  SP* P = M->stagePane();
  ui::StagePanel* Q = M->stagePanel();
  check(Q->voice().shown() && Q->voice().chips.size() == 6 && !Q->voice().dials[5].isEmpty(), "the panel beside the picked Vocal shows the same six dials and chips");
  check(P->singers() == 6, "and its singers stand in the picture");
  R.shot("vocal-7-stage-off");
  {
    const size_t u = undos();
    drag(at(Q, Q->voice().dials[3]), 0, 40);
    check(inst("width", 70) < 60 && undos() == u + 1, "a dial of the panel turns Width, one step");
    undoTo(u);
  }
  P->space(true);
  R.settle(0.5);
  S->movePlace(v, 1.7, 1.2, .1, false);
  A->edited(true);
  M->selectOnly(v);
  R.settle(0.5);
  check(P->seen(v).in && P->singers() == 6, "Space on: the Vocal stands in the room, its singers around it");
  R.shot("vocal-8-stage-on");
  auto apart = [&] {  // the nearest two, in radii
    float least = 99;
    for (int i = 0; i < P->singers(); ++i)
      for (int j = i + 1; j < P->singers(); ++j)
        if (const auto a = P->singer(i), b = P->singer(j); a.seen && b.seen) least = std::min(least, SkPoint::Distance(a.at, b.at) / std::max(a.r, b.r));
    return least;
  };
  auto allHit = [&] {
    bool all = true;
    for (int i = 0; i < P->singers(); ++i) if (P->singer(i).seen) all = all && P->hit(P->singer(i).at) == SP::Hit{SP::SingerBall, i};
    return all;
  };
  check(P->singer(1).name == "Double" && P->singer(2).name == "Double 2" && P->singer(4).name == "Higher 2" && Q->voice().names[4] == "Higher 2", "one more of a kind has its number, on its ball and its chip");
  check(apart() > 1.5f && allHit(), "no singer covers another, and each is taken where it is drawn (" + num(apart()) + " radii apart)");
  {  // in a corner
    const auto p0 = S->place(v);
    const ui::stage::RoomSize z = ui::stage::sizeOf(ui::stage::roomOf(*S));
    S->movePlace(v, z.w / 2 - .3, z.d / 2 - .3, .1, false);
    A->edited(true);
    R.settle(0.4);
    check(apart() > 1.5f && allHit(), "nor in a corner of the room (" + num(apart()) + ")");
    R.shot("vocal-8c-stage-corner");
    S->movePlace(v, p0.x, p0.y, p0.z, false);
    A->edited(true);
    R.settle(0.4);
  }
  P->zoom(1.8f);
  R.settle(0.2);
  R.shot("vocal-8a-stage-zoomed");
  P->zoom(1 / 1.8f);
  R.settle(0.2);
  auto dot = [&](int i) { const SkRect o = P->winRect(); const SP::SingerSeen s = P->singer(i); return SkPoint{o.left() + s.at.x(), o.top() + s.at.y()}; };
  auto clear_ = [&](int i) { return P->hit(P->singer(i).at) == SP::Hit{SP::SingerBall, i}; };
  {
    int other = -1;
    for (int i = 0; i < (int)S->tracks.size(); ++i) if (i != v && P->seen(i).track == i) other = i;
    M->selectOnly(other);
    R.settle(0.2);
    check(P->singers() == 0 && !Q->voice().shown(), "another channel picked: no singers");
    M->selectOnly(v);
    R.settle(0.2);
  }
  {
    const auto p0 = S->place(v);
    int k = -1;
    for (int i = 1; i < 6 && k < 0; ++i) if (clear_(i)) k = i;
    check(k > 0, "a singer lies free in the picture");
    const std::vector<sv::Singer> c0 = crew();
    const size_t u = undos();
    const SkPoint q = dot(k);
    app.pointer({PointerEvent::Move, q.x(), q.y()});
    app.pointer({PointerEvent::Down, q.x(), q.y(), 0, 1, 0});
    double worst = 0;
    for (int i = 1; i <= 10; ++i) {
      app.pointer({PointerEvent::Move, q.x() + 3.f * i, q.y() - 1.f * i, 0, 1, 0});
      const auto t0 = std::chrono::steady_clock::now();
      R.frame();
      worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }
    check(undos() == u && std::fabs(dot(k).x() - q.x() - 30) < 3, "in the hand the singer follows it, the song waits");
    std::printf("     slowest frame while a singer is dragged: %.1f ms\n", worst);
    {  // a thin slanted line that is drawn again in part comes out a little different at the cut (Skia); anything more is a mistake
      std::vector<SkColor> was((size_t)1440 * 900);
      for (int y = 0; y < 900; ++y) for (int x = 0; x < 1440; ++x) was[(size_t)(y * 1440 + x)] = R.px(x, y);
      R.redrawDiff();
      int most = 0, many = 0;
      SkIPoint where{0, 0};
      const auto off = [](SkColor a, SkColor b) { return std::max({std::abs((int)SkColorGetR(a) - (int)SkColorGetR(b)), std::abs((int)SkColorGetG(a) - (int)SkColorGetG(b)), std::abs((int)SkColorGetB(a) - (int)SkColorGetB(b))}); };
      for (int y = 0; y < 900; ++y)
        for (int x = 0; x < 1440; ++x)
          if (const int d = off(was[(size_t)(y * 1440 + x)], R.px(x, y)); d > 24) { ++many; if (d > most) most = d, where = {x, y}; }
      check(many < 12 && most < 64, "what was drawn on the way is what a full redraw draws (" + std::to_string(many) + " pixels of a line's edge, at most " + std::to_string(most) + " of 255 off, at " + std::to_string(where.x()) + ", " + std::to_string(where.y()) + ")");
    }
    R.shot("vocal-8b-singer-held");
    app.pointer({PointerEvent::Up, q.x() + 30, q.y() - 10, 0, 1, 0});
    R.settle(0.2);
    const std::vector<sv::Singer> c1 = crew();
    check(undos() == u + 1 && c1[(size_t)k].x > c0[(size_t)k].x + .02, "let go: that singer's place is in the song, one step (" + num(c0[(size_t)k].x) + " to " + num(c1[(size_t)k].x) + ")");
    bool rest = c1.size() == c0.size();
    for (size_t i = 0; rest && i < c1.size(); ++i) rest = (int)i == k || (c1[i].x == c0[i].x && c1[i].y == c0[i].y);
    const auto p1 = S->place(v);
    check(rest && p1.x == p0.x && p1.y == p0.y && p1.z == p0.z, "the others and the channel stay where they were");
    undoTo(u);
    // the hand lets go of a singer whose channel is no longer the picked one: nothing is written, the engine goes back
    {
      const SkPoint h = dot(k);
      app.pointer({PointerEvent::Move, h.x(), h.y()});
      app.pointer({PointerEvent::Down, h.x(), h.y(), 0, 1, 0});
      app.pointer({PointerEvent::Move, h.x() + 40, h.y(), 0, 1, 0});
      R.frame();
      const std::string moved = M->engine().lastParams, home = sv::liveSinger(id, c0[(size_t)k].id, c0[(size_t)k].x, c0[(size_t)k].y);
      M->selectOnly(0);
      R.settle(0.1);
      app.pointer({PointerEvent::Up, h.x() + 40, h.y(), 0, 1, 0});
      R.settle(0.1);
      check(moved != home && moved.find("vp.") != std::string::npos && M->engine().lastParams == home && undos() == u, "let go with nothing written: the engine has the song's place again");
      M->selectOnly(v);
      R.settle(0.3);
    }
    // the ball takes all of them along
    const SkPoint d0 = dot(2);
    const SkRect o = P->winRect();
    drag({o.left() + P->seen(v).at.x(), o.top() + P->seen(v).at.y()}, 60, 0);
    check(S->place(v).x > p0.x + .1 && dot(2).x() > d0.x() + 20, "the channel's ball takes all singers along");
    const std::vector<sv::Singer> c2 = crew();
    bool same = true;
    for (size_t i = 0; i < c2.size(); ++i) same = same && c2[i].x == c0[i].x && c2[i].y == c0[i].y;
    check(same, "and changes nothing in the group");
    undoTo(u);
  }
  {  // Width and Distance in the picture
    const SkRect a = P->crewRect();
    const float w0 = std::fabs(P->singer(1).at.x() - P->singer(2).at.x());
    const size_t u = undos();
    const std::string pid = "i:" + id + ":width";
    A->holdKnob(pid, true), A->turnKnob(pid, .2), A->holdKnob(pid, false);
    R.settle(0.2);
    check(std::fabs(P->singer(1).at.x() - P->singer(2).at.x()) < w0 * .5f && P->crewRect() == a, "less Width brings them together, the area stays");
    R.shot("vocal-9-stage-narrow");
    undoTo(u);
  }
  {  // real singers: S sounds does nothing, and says so
    const size_t u = undos();
    SkRect area;
    const SkRect d = Q->voice().dials[5];
    const std::string help = Q->helpAt({d.centerX(), d.centerY()}, &area);
    const double ess = inst("vess", 100);
    drag(at(Q, d), 0, 40);
    check(help.find("Robot effect only") != std::string::npos && crew().size() > 1 && inst("vess", 100) == ess, "real singers: S sounds is dimmed and stays (" + help + ")");
    R.shot("vocal-9a-real");
    sv::setAlgorithm(*S, v, "sketch");
    A->edited(true);
    R.settle(0.3);
    drag(at(Q, Q->voice().dials[5]), 0, 40);
    check(inst("vess", 100) < ess && Q->helpAt({d.centerX(), d.centerY()}, &area).find("Robot") == std::string::npos, "with the Robot effect it turns");
    undoTo(u);
  }
  // ------------------------------------------------------------------------------------------ one stage: both windows
  {
    win = vocal::open(app, v);
    R.settle(0.4);
    auto* W = win ? static_cast<vocal::Stage*>(find(find, win, "Stage of singers")) : nullptr;
    check(W != nullptr, "the Vocal window beside it");
    if (W) {
      const SkPoint p = at(W, SkRect::MakeXYWH(W->place(crew()[1]).x(), W->place(crew()[1]).y(), 0, 0));
      const SkPoint d0 = P->singer(1).at;
      const std::vector<sv::Singer> c0 = crew();
      app.pointer({PointerEvent::Move, p.x(), p.y()});
      app.pointer({PointerEvent::Down, p.x(), p.y(), 0, 1, 0});
      app.pointer({PointerEvent::Move, p.x() + 80, p.y() - 10, 0, 1, 0});
      R.settle(0.1);
      check(P->singer(1).at.x() > d0.x() + 5 && crew()[1].x == c0[1].x, "a singer in the hand there moves in the room too, before the song has it");
      app.pointer({PointerEvent::Up, p.x() + 80, p.y() - 10, 0, 1, 0});
      R.settle(0.2);
      check(crew()[1].x > c0[1].x + .05 && P->singer(1).x == crew()[1].x, "and stays there");
      R.shot("vocal-10-both");
      // closed with a singer in the hand: the engine and the room go back to the song's place
      const sv::Singer q = crew()[1];
      const SkPoint h = at(W, SkRect::MakeXYWH(W->place(q).x(), W->place(q).y(), 0, 0));
      app.pointer({PointerEvent::Move, h.x(), h.y()});
      app.pointer({PointerEvent::Down, h.x(), h.y(), 0, 1, 0});
      app.pointer({PointerEvent::Move, h.x() - 60, h.y(), 0, 1, 0});
      const std::string home = sv::liveSinger(id, q.id, q.x, q.y), moved = M->engine().lastParams;
      closeWin();
      check(moved != home && M->engine().lastParams == home && P->singer(1).x == q.x, "closed with a singer in the hand: it goes back to where the song has it");
      app.pointer({PointerEvent::Up, h.x() - 60, h.y(), 0, 1, 0});
    }
    closeWin();
  }
  for (int c : {ui::RoomCam::Top, ui::RoomCam::Inside}) {
    P->setCam(c);
    R.settle(0.3);
    R.shot(c == ui::RoomCam::Top ? "vocal-11-top" : "vocal-12-inside");
  }
  P->setCam(ui::RoomCam::Outside);

  // as it was
  M->openSection(-1, MP::kSecNone);
  undoTo(undo0);
  check((int)S->tracks.size() == v + 0 || M->strips().size() == S->tracks.size(), "undone, the Mixer follows");
  M->opts = keep;
  M->optsChanged();
  M->setPlace(place0.x(), place0.y(), width0, height0);
  R.settle(0.3);
}

}  // namespace fn
