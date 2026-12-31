// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The tracks of a group edited together (song/edit_group.cpp): a drum kit on eight microphones and a bass beside it.
// Part of clip_menu_test.cpp (--only groups).
void testEditGroups(Rig& R) {
  using T = ui::ArrTimeline;
  using Tool = ui::ArrangeScreen::Tool;
  constexpr int N = 8;
  auto load = [&](const std::string& flag) {
    std::string text = R"({"bpm":120,"tracks":[{"id":"g","kind":"group","group":true,"name":"Drums","color":"#f72585","vol":0.8,"pan":0,"fx":[],"clips":[])" + flag + "}";
    for (int i = 0; i < N; ++i) {  // the sixth microphone began to record a beat before the others
      const std::string n = std::to_string(i);
      text += R"(,{"id":"d)" + n + R"(","grp":"g","kind":"audio","name":"Mic )" + n + R"(","color":"#4cc9f0","vol":0.8,"pan":0,"fx":[],"clips":[{"id":"a)" + n + R"(","name":"Kit","buf":"b","start":4,"len":12,"off":)" + (i == 5 ? "3" : "2") + R"(,"dur":10}]})";
    }
    text += R"(,{"id":"x","kind":"audio","name":"Bass","color":"#80ed99","vol":0.8,"pan":0,"fx":[],"clips":[{"id":"z","name":"Bass","buf":"b","start":4,"len":12,"off":2,"dur":10}]}]})";
    Value v;
    std::string err;
    check(fm::json::read(text, v, err), "the drum song reads " + err);
    R.closeAll();
    auto s = std::make_unique<song::Song>();
    s->openValue(v, "edit groups");
    s->writeAudio(R.dir + "/audio_groups" + std::to_string(++R.songs), err);
    const std::vector<float> x = hits(10, .5);
    s->addAudioAs("b", x, x, 48000, err);
    R.A->openSong(std::move(s));
    R.S = R.A->song();
    R.A->view().ppb = 40;
    R.A->view().x0 = 0;
    R.A->view().y0 = 0;
    R.A->setTrackScale(.8f);
    R.A->viewChanged();
    R.settle(.6);
  };
  auto song = [&] { return fm::json::toText(R.S->value()); };
  auto same = [](double a, double b) { return std::fabs(a - b) < 1e-5; };
  auto undo = [&] { R.A->undo(); R.settle(.6); };
  auto rect = [&](const std::string& id) { int a, b; return R.S->findClip(id, a, b) ? R.A->timeline()->clipRect(a, b) : SkRect::MakeEmpty(); };
  auto win = [&](SkPoint p) { const SkRect w = R.A->timeline()->winRect(); return SkPoint{w.left() + p.x(), w.top() + p.y()}; };
  auto drag = [&](SkPoint from, SkVector by, uint32_t mods = 0) {
    const SkPoint a = win(from), b = a + by;
    R.at(PointerEvent::Move, a.x(), a.y(), 0, 0, mods);
    R.at(PointerEvent::Down, a.x(), a.y(), 0, 1, mods);
    for (float k : {.3f, 1.2f, 1.f}) { R.at(PointerEvent::Move, a.x() + by.x() * k, a.y() + by.y() * k, 0, 0, mods); R.frame(); }
    R.at(PointerEvent::Up, b.x(), b.y(), 0, 1, mods);
    R.settle(.6);
  };
  auto mid = [&](const std::string& id) { const SkRect r = rect(id); return SkPoint{r.left() + 100, r.centerY() + 3}; };
  // what holds for the clip number i of every microphone
  auto mics = [&](size_t i, const std::function<bool(const song::Clip&, int)>& f) {
    for (int t = 0; t < N; ++t) {
      const auto& cs = R.S->tracks[(size_t)t + 1].clips;
      if (i >= cs.size() || !f(cs[i], t)) return false;
    }
    return true;
  };
  auto count = [&](size_t n) { for (int t = 0; t < N; ++t) if (R.S->tracks[(size_t)t + 1].clips.size() != n) return false; return true; };
  auto bass = [&] { return fm::json::toText(R.S->value().get("tracks").at(N + 1)); };
  auto off0 = [](int t) { return t == 5 ? 3.0 : 2.0; };

  // ---- off: every track on its own
  load("");
  const std::string plain = song();
  R.A->select({"a0"}, false);
  check(R.A->selected().size() == 1, "in a plain group a clip is picked alone");
  drag(mid("a0"), {80, 0});
  check(same(R.clip("a0")->start, 6) && same(R.clip("a1")->start, 4), "and moves alone");
  undo();
  check(song() == plain, "undone");

  // ---- switched on, from a track in it
  R.A->selectTrack(3);
  R.app->frame().cmds.run("track.editTogether");
  R.settle(.6);
  check(R.S->tracks[0].editAll && R.S->tracks[1].editIn == "g" && R.S->tracks[N + 1].editIn.empty(), "the command switches its group");
  undo();
  check(song() == plain && !R.S->tracks[0].editAll, "undo switches it off");
  check(R.S->setEditAll(0, true), "on again");
  R.A->edited(false);
  R.settle(.6);
  const std::string was = song(), bass0 = bass();
  R.shot("groups_on");
  const auto steps = [&] { return R.S->history().undoSteps().size(); };
  size_t n = steps();
  auto once = [&](const std::string& what) {
    const bool one = steps() == n + 1, b = bass() == bass0;
    undo();
    check(one && b && song() == was, what + ": one undo step, and the bass outside the group stays (" + std::to_string(steps()) + ")");
  };

  // ---- pick, move, copy, delete
  R.A->select({"a2"}, false);
  check(R.A->selected().size() == N && !R.A->sel.count("z"), "one clip picks all eight");
  R.A->select({}, false);
  drag(mid("a4"), {80, 0});
  check(mics(0, [&](const song::Clip& c, int t) { return same(c.start, 6) && same(c.off, off0(t)); }), "a drag moves all eight");
  once("move");
  R.A->select({"a4"}, false);
  R.A->deleteSelection();
  R.settle();
  check(count(0), "Delete takes all eight");
  once("delete");

  // ---- cut: under one track, through all
  R.A->select({}, false);
  check(R.S->splitClips({"a3"}, 9), "a cut on one track");
  R.A->edited(true);
  R.settle();
  check(count(2) && mics(0, [&](const song::Clip& c, int t) { return same(c.len, 5) && same(c.off, off0(t)); }) && mics(1, [&](const song::Clip& c, int t) { return same(c.start, 9) && same(c.len, 7) && same(c.off, off0(t) + 5); }), "goes through all eight");
  once("cut");

  // ---- the pieces of a cut take stay sets of their own
  R.S->splitClips({"a3"}, 9);
  R.A->edited(true);
  const std::string right = R.S->tracks[1].clips[1].id;
  R.A->select({right}, false);
  check(R.A->selected().size() == N && !R.A->sel.count("a0"), "the piece behind the cut picks its eight only");
  undo();

  // ---- slip
  n = steps();
  drag(mid("a1"), {40, 0}, kShift | kAlt);
  check(mics(0, [&](const song::Clip& c, int t) { return same(c.start, 4) && same(c.len, 12) && same(c.off, off0(t) - 1); }), "slipped by a beat in all eight (" + std::to_string(R.clip("a0")->off) + ")");
  once("slip");
  drag(mid("a1"), {160, 0}, kShift | kAlt);
  check(mics(0, [&](const song::Clip& c, int t) { return same(c.off, off0(t) - 2); }), "it stops for all where the first recording begins, so they stay in phase");
  undo();

  // ---- edges: with the clip not selected before
  R.A->select({}, false);
  { const SkRect r = rect("a2"); n = steps(); drag({r.right() - 2, r.bottom() - 2}, {-80, 0}); }
  check(mics(0, [&](const song::Clip& c, int) { return same(c.len, 10) && same(c.start, 4); }), "a trim at the end trims all eight");
  once("trim");
  R.A->select({"a2"}, false);
  { const SkRect r = rect("a2"); n = steps(); drag({r.left() + 2, r.bottom() - 2}, {40, 0}); }
  check(mics(0, [&](const song::Clip& c, int t) { return same(c.start, 5) && same(c.off, off0(t) + 1); }), "at the start too, selected before");
  once("trim at the start");
  // one that ends elsewhere (a tail left longer by hand) keeps its end
  R.S->setEditAll(0, false);
  R.S->editClip("a7", "test", [&](Value& v) { v = fm::objWith(v, fm::key("len"), Value::num(9)); return true; }, false);
  R.S->setEditAll(0, true);
  R.A->edited(true);
  R.settle();
  R.A->select({"a2"}, false);
  { const SkRect r = rect("a2"); drag({r.right() - 2, r.bottom() - 2}, {-80, 0}); }
  check(same(R.clip("a2")->len, 10) && same(R.clip("a0")->len, 10) && same(R.clip("a7")->len, 9), "a clip with an end of its own keeps it");
  while (song() != was && R.S->canUndo()) undo();

  // ---- fades go along, the gain does not
  R.A->setTrackScale(1.4f);
  R.A->viewChanged();
  R.settle(.6);
  R.A->select({}, false);
  n = steps();
  { const SkRect r = rect("a1"); drag({r.left() + 9, T::lineY(r)}, {40, 0}); }
  check(R.clip("a1")->fi > .5 && mics(0, [&](const song::Clip& c, int) { return same(c.fi, R.clip("a1")->fi); }), "a fade fades all eight (" + std::to_string(R.clip("a1")->fi) + ")");
  once("fade");
  { const SkRect r = rect("a1"); drag({r.centerX(), T::lineY(r) + 1}, {0, 18}); }
  check(same(R.clip("a1")->gain, -6) && same(R.clip("a0")->gain, 0) && same(R.clip("a2")->gain, 0), "the gain is each microphone's own (" + std::to_string(R.clip("a1")->gain) + ", " + std::to_string(R.clip("a0")->gain) + ")");
  while (song() != was && R.S->canUndo()) undo();

  // ---- locked: one holds all
  R.S->lockClips({"a6"}, true);
  R.A->edited(false);
  check(R.clip("a0")->held, "one locked clip holds the set");
  R.S->splitClips({"a0"}, 9);
  check(count(1), "nothing is cut then");
  while (song() != was && R.S->canUndo()) undo();

  // ---- a range on one track stands on all of them
  R.A->setTool(Tool::Marquee);
  { const SkRect r = rect("a2"); drag({R.A->timeline()->xOf(6), r.centerY()}, {80, 0}); }
  check(R.A->range.on() && R.A->rangeSel().tracks.size() == N, "a range on one microphone stands on all eight");
  R.shot("groups_range");
  R.A->setRange({});
  R.A->setTool(Tool::Pointer);
  R.settle();

  // ---- warp: one marker, eight recordings, every hit still together
  R.A->select({}, false);
  std::vector<song::WarpPt> w{{0, 0}, {3, 6.4}, {10, 20}};  // the hit at 3 s (song beat 8) is played 0.4 beat later
  n = steps();
  check(R.S->setWarp("a0", true, &w, false), "a marker moved in one recording");
  R.A->edited(true);
  R.settle();
  auto drift = [&](const std::string& lead) {  // the furthest a moment of the take lies from itself on another microphone, in beats
    double apart = 0;
    for (double s = 1; s <= 8; s += .25)
      for (int t = 0; t < N; ++t) apart = std::max(apart, std::fabs(R.S->beatOfSecond(*R.clip("a" + std::to_string(t)), s + (t == 5 ? .5 : 0)) - R.S->beatOfSecond(*R.clip(lead), s)));
    return apart;
  };
  check(same(R.S->beatOfSecond(*R.clip("a0"), 3), 8.4) && drift("a0") < 1e-6, "every microphone follows, none drifts (" + std::to_string(drift("a0")) + " beats)");
  check(!R.clip("z")->warpOn, "the bass is not warped");
  once("warp");
  // the sixth one, that began to record earlier, leads just as well
  w = {{0, 0}, {4, 7.5}, {10, 20}};
  R.S->setWarp("a5", true, &w, false);
  R.A->edited(true);
  R.settle();
  check([&] { double apart = 0; for (double s = 1; s <= 8; s += .25) apart = std::max(apart, std::fabs(R.S->beatOfSecond(*R.clip("a0"), s) - R.S->beatOfSecond(*R.clip("a5"), s + .5))); return apart < 1e-6 && drift("a0") < 1e-6; }(), "any of them may lead");
  R.A->select({"a0"}, false);
  R.A->openWarpView("a0");
  R.settle(.6);
  check(R.A->warpBar()->clips().size() == N, "the warp view shows all eight (" + std::to_string(R.A->warpBar()->clips().size()) + ")");
  R.shot("groups_warp");
  R.A->setTool(Tool::Pointer);
  R.settle();
  // cut and moved after the warp they still lie on each other
  R.S->splitClips({"a2"}, 9);
  R.A->edited(true);
  R.settle();
  check(count(2) && drift("a0") < 1e-6, "cut after the warp: still together");
  while (song() != was && R.S->canUndo()) undo();
  check(song() == was, "all undone");

  // the same with a tempo that changes under the clips: what sounds at one moment before still does
  R.S->setTempoMap({{0, 120}, {8, 90}, {12, 150}}, false);
  R.A->edited(true);
  R.settle();
  w = R.S->warpMarks(*R.clip("a0"));
  w.insert(w.begin() + 1, {.75, w[1].b * .75 / w[1].s + .3});
  std::sort(w.begin(), w.end(), [](const song::WarpPt& p, const song::WarpPt& q) { return p.s < q.s; });
  for (size_t i = 1; i < w.size(); ++i) w[i].b = std::max(w[i].b, w[i - 1].b + .01);
  { const double gap = R.S->tempo.secOf(R.S->recStart(*R.clip("a0"))) - R.S->tempo.secOf(R.S->recStart(*R.clip("a5")));
    R.S->setWarp("a0", true, &w, false);
    R.A->edited(true);
    R.settle();
    double apart = 0;
    for (double s = 1; s <= 8; s += .25) apart = std::max({apart, std::fabs(R.S->beatOfSecond(*R.clip("a5"), s + gap) - R.S->beatOfSecond(*R.clip("a0"), s)), std::fabs(R.S->beatOfSecond(*R.clip("a3"), s) - R.S->beatOfSecond(*R.clip("a0"), s))});
    check(R.clip("a5")->warpOn && apart < 1e-4, "with tempo changes in the song too (" + std::to_string(apart) + ", " + std::to_string(gap) + " s)"); }
  while (song() != was && R.S->canUndo()) undo();

  // ---- repeats: a corner pulled on one repeats all
  auto a = R.S->tracks[1].clips.size();
  { song::Song::Repeats q; check(a == 1 && R.S->openRepeats("a0", q), "repeats open"); }
  { const SkRect r = rect("a0");
    SkPoint corner{r.right() - 3, r.top() + 3};
    for (float y = 1; y < r.height() && R.A->timeline()->hitAt(corner).zone != ui::ArrHit::Repeat; y += 1) corner = {r.right() - 3, r.top() + y};
    check(R.A->timeline()->hitAt(corner).zone == ui::ArrHit::Repeat, "the corner is found");
    drag(corner, {480, 0}); }
  check(count(2) && mics(1, [&](const song::Clip& c, int) { return same(c.start, 16) && same(c.len, 12); }), "a repeat of one is a repeat of all eight");
  while (song() != was && R.S->canUndo()) undo();

  // ---- saved, opened, ungrouped, nested
  { std::string err; const std::string path = R.dir + "/groups.421"; R.S->saveCopy(path, err); song::Song q;
    check(q.open(path, err) && q.tracks[0].editAll && q.tracks[1].editIn == "g" && q.editMates("a0").size() == N, "saved with the song " + err); }
  R.S->ungroup(0);
  check(R.S->editMates("a0").size() == 1 && R.S->tracks[0].editIn.empty(), "ungrouped: each on its own");
  undo();

  // ---- takes: the same take on every microphone
  R.S->setEditAll(0, false);
  for (int k = 0; k < 3; ++k)
    for (int t : {1, 2}) {
      Value c;
      std::string err;
      fm::json::read(R"({"name":"Take","buf":"b","start":24,"len":4,"off":)" + std::to_string(k * 4) + R"(,"dur":10})", c, err);
      takes::add(*R.S, t, {{24, 28, {c}}}, "Record");
    }
  R.S->setEditAll(0, true);
  R.A->edited(true);
  R.settle();
  { const auto sets = takes::of(*R.S, 1), other = takes::of(*R.S, 2);
    check(sets.size() == 1 && other.size() == 1 && sets[0].P.size() == 3, "three takes on two microphones");
    n = steps();
    if (sets.size() == 1) check(R.A->useTake(1, sets[0].P[0].k, 25, -1e9, 1e9), "use the first take on one"); }
  auto plays = [&](int t) { for (const song::Clip& c : R.S->tracks[(size_t)t].clips) if (c.start < 25 && c.start + c.len > 25) return c.off; return -1.0; };
  check(same(plays(1), 0) && same(plays(2), 0) && steps() == n + 1, "the other plays its first take too, in one undo step (" + std::to_string(plays(1)) + ", " + std::to_string(plays(2)) + ")");
  { const auto sets = takes::of(*R.S, 1); if (sets.size() == 1) R.A->useTake(1, sets[0].P[1].k, 25, 25.0, 26.0); }
  auto at = [&](int t, double b) { for (const song::Clip& c : R.S->tracks[(size_t)t].clips) if (c.start < b && c.start + c.len > b) return c.off - c.start; return -99.0; };
  check(same(at(1, 25.5), 4 - 24) && same(at(2, 25.5), 4 - 24) && same(at(2, 27), -24), "a part of another take: on both the same part");
  R.shot("groups_takes");
}
