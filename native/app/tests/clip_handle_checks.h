// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The handles on every audio clip (Ilja's pick HN1, 27 Dec 2026): the line at the top = gain, its squares = fades, the lower edge
// slides the sound. Part of clip_menu_test.cpp (--only handles).
void testHandles(Rig& R) {
  using T = ui::ArrTimeline;
  using Z = ui::ArrHit;
  R.fresh();
  R.A->view().ppb = 40;
  R.A->view().x0 = 0;
  R.A->setTrackScale(1.4f);
  R.A->viewChanged();
  R.settle();
  auto rect = [&](const std::string& id) { int a, b; return R.S->findClip(id, a, b) ? R.A->timeline()->clipRect(a, b) : SkRect::MakeEmpty(); };
  auto win = [&](SkPoint p) { const SkRect w = R.A->timeline()->winRect(); return SkPoint{w.left() + p.x(), w.top() + p.y()}; };
  std::string during;
  auto drag = [&](SkPoint from, SkPoint to, uint32_t press = 0, uint32_t mods = 0) {
    const SkPoint a = win(from), b = win(to);
    R.at(PointerEvent::Move, a.x(), a.y(), 0, 0, press);
    R.at(PointerEvent::Down, a.x(), a.y(), 0, 1, press);
    for (float k : {.3f, 1.2f, 1.f}) { R.at(PointerEvent::Move, a.x() + (b.x() - a.x()) * k, a.y() + (b.y() - a.y()) * k, 0, 0, mods); R.frame(); }
    if (!during.empty()) R.shot(during);
    during.clear();
    R.at(PointerEvent::Up, b.x(), b.y(), 0, 1, mods);
    R.settle(.6);  // two drags are no double-click
  };
  auto twice = [&](SkPoint q) {
    const SkPoint p = win(q);
    for (int n : {1, 2}) { R.at(PointerEvent::Down, p.x(), p.y(), 0, n); R.at(PointerEvent::Up, p.x(), p.y(), 0, n); }
    R.settle(.6);
  };
  auto same = [](double a, double b) { return std::fabs(a - b) < 1e-5; };
  auto undo = [&] { R.A->undo(); R.settle(.6); };
  auto song = [&] { return fm::json::toText(R.S->value()); };
  auto zone = [&](SkPoint p) { return R.A->timeline()->hitAt(p).zone; };
  auto line = [&](const std::string& id, float f = .5f) { const SkRect r = rect(id); return SkPoint{r.left() + r.width() * f, T::lineY(r) + 1}; };
  auto foot = [&](const std::string& id, float f = .4f) { const SkRect r = rect(id); return SkPoint{r.left() + r.width() * f, r.bottom() - 2}; };
  R.A->select({}, false);
  const std::string was = song();

  // where they are
  const SkRect r3 = rect("c3");
  check(zone(line("c3")) == Z::Gain && zone(line("c3", .2f)) == Z::Gain, "the line at the top of an audio clip is its gain, all along");
  check(zone({r3.left() + 9, T::lineY(r3)}) == Z::FadeIn && zone({r3.right() - 9, T::lineY(r3)}) == Z::FadeOut, "its ends are the fades");
  check(zone(foot("c3")) == Z::Slide && zone({r3.left() + 2, r3.bottom() - 2}) == Z::ResizeL && zone({r3.right() - 2, r3.bottom() - 2}) == Z::ResizeR, "its lower edge slides the sound, the ends still resize");
  check(zone({r3.centerX(), r3.centerY()}) == Z::Body && zone({r3.centerX(), r3.top() + 6}) == Z::Body, "between them, and on its name, the clip moves");
  const SkRect m = rect("m1");
  check(zone({m.centerX(), T::lineY(m)}) == Z::Body && zone({m.centerX(), m.bottom() - 2}) == Z::Body, "notes have none of it");
  R.at(PointerEvent::Move, 2, 2);
  R.settle(.3);
  R.shot("handles_rest");

  // the gain: from where the hand takes it, three points a dB
  during = "handles_gain";
  drag(line("c3"), line("c3") + SkVector{0, 18});
  check(same(R.clip("c3")->gain, -6) && R.S->history().undoSteps().back().label == "Clip gain", "18 points down: 6 dB softer (" + std::to_string(R.clip("c3")->gain) + ")");
  {
    const float z = R.A->timeline()->waveScaleOf("c3");
    R.S->setClipGain("c3", -24);
    R.A->edited(false);
    R.at(PointerEvent::Move, 2, 2);
    R.settle(.3);
    const SkPoint p = win({r3.centerX(), r3.centerY()});
    R.at(PointerEvent::Move, p.x(), p.y());
    R.settle(.3);
    check(R.A->timeline()->waveScaleOf("c3") <= z + .01f, "under the pointer the wave does not grow back: it shows how soft the clip is");
    undo();
  }
  check(R.clip("c3")->start == 8, "the clip stays");
  drag(line("c3"), line("c3") + SkVector{0, -90});
  check(same(R.clip("c3")->gain, 12), "it ends at +12 dB");
  drag(line("c3"), line("c3") + SkVector{0, 30}, 0, kShift);
  check(same(R.clip("c3")->gain, 11), "Shift: ten times finer (" + std::to_string(R.clip("c3")->gain) + ")");
  twice(line("c3"));
  check(same(R.clip("c3")->gain, 0), "a double-click: 0 dB");
  while (song() != was && R.S->canUndo()) undo();
  check(song() == was, "undone");
  twice(line("c3"));
  check(song() == was && R.A->editingAudio(), "at 0 dB a double-click opens the clip, as anywhere on it");
  KeyEvent esc;
  esc.down = true;
  esc.key = Key::Escape;
  R.app->key(esc);
  R.settle(.6);
  R.A->view().ppb = 40;
  R.A->view().x0 = 0;
  R.A->setTrackScale(1.4f);
  R.A->viewChanged();
  R.settle(.6);

  // with a key the line and the lower edge are the clip
  const size_t n0 = R.S->tracks[0].clips.size();
  drag(line("c3"), line("c3") + SkVector{0, 1} + SkVector{320, 0}, kShift, kShift);
  check(R.S->tracks[0].clips.size() == n0 + 1 && same(R.clip("c3")->gain, 0), "Shift on the line drags out a copy");
  while (song() != was && R.S->canUndo()) undo();
  R.A->select({}, false);

  // fades: the square goes with the hand
  {
    const SkRect r = rect("c3");
    drag({r.left() + 9, T::lineY(r)}, {r.left() + 60, T::lineY(r) + 8});
    check(std::fabs(R.clip("c3")->fi - 1.5) < .01 && zone({r.left() + 60, T::lineY(r)}) == Z::FadeIn, "a fade in of 60 points, its square stands there (" + std::to_string(R.clip("c3")->fi) + ")");
    during = "handles_fades";
    drag({r.right() - 9, T::lineY(r)}, {r.right() - 40, T::lineY(r)});
    check(std::fabs(R.clip("c3")->fo - 1) < .01, "and a fade out");
    drag({r.left() + 60, T::lineY(r)}, {r.left() + 9, T::lineY(r)});
    check(same(R.clip("c3")->fi, 0) && std::fabs(R.clip("c3")->fo - 1) < .01, "pulled back to the corner it is gone");
  }
  while (song() != was && R.S->canUndo()) undo();

  // the sound slides, the clip stays: in grid steps, with Cmd / Ctrl freely
  R.A->select({}, false);
  during = "handles_slide";
  drag(foot("c3"), foot("c3") + SkVector{-80, 0});
  check(same(R.clip("c3")->off, 4) && R.clip("c3")->start == 8 && same(R.clip("c3")->len, 4), "the lower edge: the sound slides two beats, the clip stays (" + std::to_string(R.clip("c3")->off) + ")");
  check(R.S->history().undoSteps().back().label == "Slip clips", "the same step as Shift+Alt-drag");
  undo();
  drag(foot("c3"), foot("c3") + SkVector{-47, 0}, 0, kPrimary);
  check(std::fabs(R.clip("c3")->off - 2 - 47 / 40.) < .03, "with Cmd / Ctrl off the grid (" + std::to_string(R.clip("c3")->off) + ")");
  undo();
  drag(foot("c2", .2f), foot("c2", .2f) + SkVector{40, 0});
  check(song() == was, "a clip that plays its whole recording stays as it is, and says why");

  // a repeated clip: every repeat gets the gain
  {
    song::Song::Repeats r;
    R.S->openRepeats("c3", r);
    R.S->layRepeats(r, 8, 16, false);
    R.A->edited(true);
    R.A->select({}, false);
    R.settle(.3);
    drag(line("c3", .3f), line("c3", .3f) + SkVector{0, 9});
    const auto ch = R.S->chainOf("c3");
    check(ch.size() == 2 && same(R.clip(ch[0])->gain, -3) && same(R.clip(ch[1])->gain, -3), "a repeated clip gets softer in all its repeats");
    R.at(PointerEvent::Move, 2, 2);
    R.settle(.3);
    R.shot("handles_repeats");
    twice(line(ch[1], .3f));
    check(same(R.clip(ch[0])->gain, 0) && same(R.clip(ch[1])->gain, 0), "and a double-click on one of them sets all to 0 dB");
  }
  while (song() != was && R.S->canUndo()) undo();

  // locked clips and low rows
  R.S->lockClips({"c3"}, true);
  R.A->edited(false);
  check(zone(line("c3")) == Z::Body && zone(foot("c3")) == Z::Body, "a locked clip has no handles");
  R.S->lockClips({"c3"}, false);
  R.A->edited(false);
  R.A->setTrackScale(.5f);
  R.settle(.3);
  const SkRect low = rect("c3");
  check(T::handleRoom(low) || zone({low.centerX(), low.bottom() - 2}) == Z::Body, "on a very low row all of the clip moves it");
  R.at(PointerEvent::Move, 2, 2);
  R.settle(.3);
  R.shot("handles_low");
  R.A->setTrackScale(1);
  R.settle(.3);

  // the playhead's line over them, and the editor open in the clip
  R.A->setTrackScale(1.4f);
  R.A->locate(10);
  R.settle(.3);
  {
    const SkRect r = rect("c3");
    const SkPoint on{(float)(r.left() + 2 * R.A->view().ppb + 1), T::lineY(r) + 1};
    check(R.A->timeline()->aimAt(on).what == T::Aim::Playhead && R.A->timeline()->aimAt(on + SkVector{30, 0}).hit.zone == Z::Gain, "the playhead is taken before the gain's line it crosses");
    drag(on, on + SkVector{(float)(R.A->view().ppb), 20});
    check(std::fabs(R.A->beatNow() - 11) < .1 && same(R.clip("c3")->gain, 0), "and pulled: the playhead moves, the gain stays (" + std::to_string(R.A->beatNow()) + ")");
  }
  R.A->locate(0);
  twice({rect("c3").centerX(), rect("c3").centerY()});
  R.settle(1);
  if (check(R.A->lanesOn("c3"), "a double-click on its middle opens the editor in it"); R.A->lanesOn("c3")) {
    const SkRect r = rect("c3"), s = R.A->timeline()->soundRect(*R.clip("c3"), r);
    check(s.bottom() < r.bottom() - 10 && zone({s.centerX(), s.bottom() - 2}) == Z::Slide && zone({s.centerX(), T::lineY(s) + 1}) == Z::Gain && zone({s.centerX(), r.bottom() - 2}) == Z::Body,
          "in the open clip the handles are on its wave, not on the lanes under it");
    R.shot("handles_open");
    R.A->audioBar()->close();
    R.settle(.6);
  }
}
