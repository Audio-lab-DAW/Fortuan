// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a Vocal's quick settings and its singers over 421Thalamus (run by mixer_test.cpp with --only vocalEngine, where the
// app is built with the sound engine): a lane on "Lead" is heard, a singer dragged to the left is heard on the left while it is still
// held, and the lead sings on meanwhile.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "cmds/more_commands.h"
#include "core/app_core.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"
#include "mixer/stage.h"
#include "song/engine.h"
#include "song/vocals.h"

namespace fn {

inline void vocalEngineChecks(Host& host, const char* argv0, const std::string& songPath, const std::function<void(bool, const std::string&)>& check) {
  using SP = ui::StagePane;
  namespace sv = song::vocals;
  song::useThalamus(argv0);
  auto app = std::make_unique<AppCore>(host, 0, false);
  const int W = 1440, H = 900;
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
  const auto t0 = std::chrono::steady_clock::now();
  const auto clock = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
  double el = 0, er = 0;
  std::vector<double> way;  // the level at every step
  const auto run = [&](double s, const std::function<bool()>& until = nullptr) {
    const double end = clock() + s;
    while (clock() < end) {
      const double now = clock();
      app->arrangement()->engine().poll();
      if (app->needsFrame(now)) app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 16.7});
      if (app->arrangement()) { const song::Meter& m = app->arrangement()->masterNow(); el += m.l * m.l; er += m.r * m.r; way.push_back(std::max(m.l, m.r)); }
      if (until && until()) return true;
      const double left = 1 / 60. - (clock() - now);
      if (left > 0) std::this_thread::sleep_for(std::chrono::duration<double>(left));
    }
    return false;
  };
  const auto num = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return std::string(b); };
  struct Heard { double side, loud; };
  const auto hear = [&](double s) { el = er = 0; way.clear(); run(s); const double n = std::max<double>(1, (double)way.size()); return Heard{10 * std::log10((el + 1e-9) / (er + 1e-9)), 10 * std::log10((el + er) / n + 1e-9)}; };
  run(.2);
  check(app->openSong(songPath), "the song opens with 421Thalamus");
  ui::ArrangeScreen* A = app->arrangement();
  song::Song* S = A->song();
  const int v = cmds::addInstrumentTrack(*app, "thrt", "Add a Vocal track");
  check(v >= 0, "a Vocal track");
  if (v < 0) return;
  const std::string id = S->tracks[(size_t)v].id;
  const std::string clip = S->addMidiClip(v, 0, 64);
  std::vector<song::Song::ENote> ns;
  for (int i = 0; i < 16; ++i) { song::Song::ENote e; e.s = i * 4; e.l = 3.95; e.p = 57; ns.push_back(e); }
  S->setClipNotes(clip, ns, false);
  sv::setText(*S, clip, "la la la la la la la la la la la la la la la la");
  sv::setPerson(*S, v, "sol");
  sv::setAlgorithm(*S, v, "sketch");  // no network here: a real singer would be silent. Finished lines take the same way out (vox_check)
  sv::setCrew(*S, v, {{1, "lead", "", 0, 0, false}});
  S->setTrackFlag(v, "solo", true);
  A->edited(true);
  run(.5);
  const auto play = [&] { A->locate(0); A->togglePlay(); const bool on = run(6, [&] { return A->masterNow().l > .003f; }); run(.6); return on; };
  const auto stop = [&] { A->togglePlay(); run(4, [&] { return A->masterNow().l < 1e-4f && A->masterNow().r < 1e-4f; }); };
  check(play(), "it sings");
  const Heard plain = hear(3);
  stop();

  // ---- a lane on Lead: a quarter of the level all the way
  song::Pt a, b;
  a.b = 0, a.v = .125, b.b = 64, b.v = .125;
  S->setPoints(v, "p:i:" + id + ":vlead", "", {a, b}, false, "Lane");
  A->edited(true);
  run(.4);
  play();
  const Heard low = hear(3);
  stop();
  check(std::fabs(plain.loud - low.loud - 12) < 2.5, "a lane on Lead at 25 % is heard 12 dB softer (" + num(plain.loud) + ", then " + num(low.loud) + " dB)");
  S->undo();
  A->edited(true);

  // ---- a singer in the hand, in the Stage view
  sv::setCrew(*S, v, {{1, "lead", "", 0, 0, true}, {2, "dbl", "", .9, 0, false}});
  A->edited(true);
  if (A->mixer()->hidden()) A->toggleMixer();
  ui::MixerPanel* M = A->mixer();
  M->setView(ui::MixerOpts::kStage);
  M->selectOnly(v);
  run(.5);
  SP* P = M->stagePane();
  P->setCam(ui::RoomCam::Top);
  run(.3);
  const auto press = [&](SkPoint q, PointerEvent::Kind k) { app->pointer({k, q.x(), q.y(), 0, 1, 0}); };
  const auto dot = [&](int i) { const SkRect o = P->winRect(); const SP::SingerSeen s = P->singer(i); return SkPoint{o.left() + s.at.x(), o.top() + s.at.y()}; };
  check(P->singers() == 2 && P->hit(P->singer(1).at) == SP::Hit{SP::SingerBall, 1}, "the double lies free in the picture");
  play();
  const Heard right = hear(2);
  const size_t u = S->history().undoSteps().size();
  SkPoint from = dot(1);
  const float mid = P->singer(0).at.x() + P->winRect().left(), to = 2 * mid - from.x();
  press(from, PointerEvent::Move);
  press(from, PointerEvent::Down);
  for (int i = 1; i <= 12; ++i) { press({from.x() + (to - from.x()) * i / 12, from.y()}, PointerEvent::Move); run(.03); }
  run(.4);
  const Heard left = hear(2);
  check(right.side < -3 && left.side > 3 && S->history().undoSteps().size() == u, "dragged from right to left and still held: heard on the left (" + num(right.side) + ", then " + num(left.side) + " dB), the song not yet written");
  press({to, from.y()}, PointerEvent::Up);
  run(.6);
  const Heard kept = hear(1.5);
  check(kept.side > 3 && sv::crew(S->trackValue(v))[1].x < -.5 && S->history().undoSteps().size() == u + 1, "let go: it stays there (" + num(kept.side) + " dB), one step");
  stop();

  // ---- the lead sings on while another one is dragged
  sv::setCrew(*S, v, {{1, "lead", "", 0, 0, false}, {2, "dbl", "", .9, .5, false}});
  A->edited(true);
  run(.5);
  M->selectOnly(v);
  run(.3);
  play();
  hear(2);
  std::vector<double> calm = way;
  from = dot(1);
  press(from, PointerEvent::Move);
  press(from, PointerEvent::Down);
  way.clear();
  for (int i = 1; i <= 60; ++i) { press({from.x() - 30 + 30 * (float)std::cos(i * .2), from.y() + 3 * (float)std::sin(i * .3)}, PointerEvent::Move); run(.03); }
  std::vector<double> held = way;
  press(from, PointerEvent::Up);
  const auto low5 = [](std::vector<double> x) { std::sort(x.begin(), x.end()); return x.empty() ? 0.0 : x[x.size() / 20]; };
  check(low5(held) > low5(calm) * .5, "no gap in the lead while the double is dragged about (its quiet moments " + num(1000 * low5(held)) + " against " + num(1000 * low5(calm)) + ")");
  stop();
  app.reset();
}

}  // namespace fn
