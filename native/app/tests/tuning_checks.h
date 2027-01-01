// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Own tunings (song/tuning.h, rest/tuning_window.h): included by clip_menu_test.cpp, --only tuning.
#pragma once

void testTuning(Rig& R) {
  using song::Tuning;
  keySong(R);
  song::Song*& S = R.S;
  const auto closeTo = [](double a, double b) { return std::fabs(a - b) < 0.01; };
  const auto steps = [&] { return S->history().undoSteps().size(); };
  const auto tun = [&] { return S->value().get("tun"); };
  const auto text = [&](const char* id) {  // what the engine is told about a track
    const fm::Value l = S->sceneLive(48000, "").get("nodes");
    for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").str() == id) return std::string(l.at(i).get("inst").get("tun").str());
    return std::string("no such track");
  };
  const std::string plain = fm::json::toText(S->sceneLive(48000, "")), file0 = fm::json::toText(S->value());
  check(plain.find("\"tun\"") == std::string::npos && tun().isNull(), "a song without a tuning keeps nothing and tells the engine nothing");

  // Scala files
  { Tuning t = Tuning::equal();
    std::string err;
    check(t.readScala("! just.scl\r\n!\r\nFive limit\r\n 7\r\n!\r\n 9/8\r\n 5/4 a third\r\n 498.045\r\n 3/2\r\n 5/3\r\n 15/8\r\n 2\r\n", "just", err) && t.steps() == 7 && closeTo(t.at(1), 203.91) && closeTo(t.at(2), 386.314) && closeTo(t.at(3), 498.045) && closeTo(t.round(), 1200),
          "a Scala file reads: ratios, cents, a whole number, comments, Windows line ends (" + err + ")");
    Tuning u = Tuning::equal();
    check(u.readScala(t.scala(), "x", err) && u.steps() == 7 && closeTo(u.at(2), t.at(2)) && u.name == t.name, "and one we wrote reads the same");
    const Tuning was = u;
    int bad = 0;
    for (const char* s : {"", "Name only", "Name\n3\n9/8\n5/4\n", "Name\n0\n", "Name\n2\n1/0\n2/1\n", "Name\n2\nabc\n2/1\n", "Name\n99999\n100.0\n", "Name\n-4\n"}) bad += !u.readScala(s, "x", err) && !err.empty();
    check(bad == 8 && fm::equal(u.value(), was.value()), "a broken file is refused with a reason, and changes nothing (" + std::to_string(bad) + " of 8)");
    bool all = song::readyTunings().size() >= 10;
    for (auto& r : song::readyTunings()) { const Tuning x = r.make(); Tuning y = Tuning::equal(); all = all && x.steps() > 0 && x.name == r.name && y.readScala(x.scala(), "x", err) && y.steps() == x.steps() && closeTo(y.round(), x.round()); }
    check(all, "every ready-made scale goes through a file and back"); }

  // the window
  R.A->selTrack = 1;
  R.app->frame().cmds.run("song.tuning");
  R.settle();
  ui::View* n = R.findTop("tuning keys");
  if (!n) { check(false, "the Tuning window opens"); return; }
  const size_t s0 = steps();
  const SkRect r = n->winRect();
  const float w = (r.width() - 16) / 12, x = r.left() + 8 + w * 4.4f, y = r.top() + 140;  // E
  R.at(PointerEvent::Down, x, y);
  R.at(PointerEvent::Up, x, y);
  R.settle();
  check(steps() == s0 && tun().isNull(), "a click only plays the key");
  R.at(PointerEvent::Down, x, y);
  R.at(PointerEvent::Move, x, y + 6);
  R.frame();
  check(closeTo(Tuning::of(tun()).at(4), 390), "dragged down, the key is lower while the hand is still on it: " + std::to_string(Tuning::of(tun()).at(4)));
  R.at(PointerEvent::Move, x, y + 8.4f);
  R.at(PointerEvent::Up, x, y + 8.4f);
  R.settle();
  check(closeTo(Tuning::of(tun()).at(4), 386) && steps() == s0 + 1 && S->undoLabel() == "Tuning", "the drag is one undo step, in whole cents");
  check(R.findTop("E: 14 cents lower. " + rest::tunedKey(Tuning::of(tun()), 64)), "the window says where the key is");
  R.shot("tuning_drag");
  check(!text("l").empty() && text("l") == text("m") && text("l").substr(0, 3) == "60 ", "every instrument track hears of it: " + text("l"));
  {  // a track may stay on 12-TET
    const int at = S->trackIndex("l");
    S->setTrackFlags({{at, true}}, "tet", "Stay on 12-TET", true); R.A->edited(true);
    check(text("l").empty() && !text("m").empty(), "a track on 12-TET hears no tuning, the others still do");
    S->undo(); R.A->edited(true);
    check(text("l") == text("m"), "and back");
  }
  // saved and opened again
  { std::string err;
    const std::string file = R.dir + "/tuning.421";
    check(S->saveCopy(file, err), "save: " + err);
    song::Song b;
    check(b.open(file, err) && fm::equal(b.value().get("tun"), tun()), "a saved song opens with its tuning"); }
  S->undo(); R.A->edited(true); R.settle();
  check(fm::json::toText(S->value()) == file0 && fm::json::toText(S->sceneLive(48000, "")) == plain && Tuning::of(tun()).usual(), "one Undo and the song is as it was, letter for letter");
  S->redo(); R.A->edited(true); R.settle();
  check(closeTo(Tuning::of(tun()).at(4), 386), "Redo");
  // never past its neighbour
  R.at(PointerEvent::Down, x, y); R.at(PointerEvent::Move, x, y + 400); R.at(PointerEvent::Up, x, y + 400); R.settle();
  check(closeTo(Tuning::of(tun()).at(4), 300), "a key stops at its neighbour");
  // files through the window
  auto* W = static_cast<rest::TuningWindow*>(rest::findSheet("tuning"));
  if (!W) { check(false, "the open window is found by its name"); return; }
  const std::string scl = R.dir + "/own.scl";
  check(W->saveFile(R.dir + "/own") && fs::exists(scl), "saved as a Scala file, with its ending");
  R.click("Reset"); R.settle();
  check(tun().isNull(), "Reset: the usual tuning, and the song keeps nothing");
  R.app->filesDropped({scl}, 0, 0); R.settle();
  check(closeTo(Tuning::of(tun()).at(4), 300), "a scale file dropped on the window's app loads");
  { std::ofstream f(R.dir + "/bad.scl"); f << "no scale\n"; }
  const fm::Value was = tun();
  check(!W->loadFile(R.dir + "/bad.scl") && !W->loadFile(R.dir + "/none.scl") && fm::equal(tun(), was), "a file that is no scale changes nothing");
  { Tuning t = song::readyTuning("Equal 31")->make(); S->setTuning(t.value(), false); R.A->edited(true); R.settle(); R.shot("tuning_many"); }
  { Tuning t = song::readyTuning("Pure major")->make(); t.root = 2; t.a4 = 432; S->setTuning(t.value(), false); R.A->edited(true); R.settle(); R.shot("tuning_pure"); }
  // ready-made scales, special pitches, your own, new songs
  { std::set<std::string> names;
    bool good = true;
    for (auto& r : song::readyTunings()) {
      const Tuning x = r.make();
      good = good && names.insert(r.name).second && x.name == r.name && std::fabs(x.at(0)) <= 50 && x.round() + x.at(0) >= x.at(x.steps() - 1);
      for (int i = 1; i < x.steps(); ++i) good = good && x.c[(size_t)i - 1] >= x.at(i - 1);
    }
    check(good, "every ready-made scale rises, and has a name of its own");
    bool hit = true;
    std::string all;
    for (auto& p : song::readyPitches()) if (p.hz > 0) { Tuning t = Tuning::equal(); const int k = t.hear(p.hz); hit = hit && k >= 0 && closeTo(t.hz(k), p.hz); all += rest::tunedKey(t, k) + " A" + std::to_string(t.a4).substr(0, 6) + ", "; }
    check(hit, "a key gets the very frequency: " + all);
    Tuning t = Tuning::equal();
    check(noteClass(t.hear(528)) == std::string("C") && closeTo(t.a4, 443.99) && t.hear(1) < 0 && t.hear(NAN) < 0 && closeTo(t.a4, 443.99), "528 Hz is a C, and a wrong number changes nothing");
    Tuning sl = song::readyTuning("Slendro (gamelan)")->make();
    check(sl.hear(300) >= 0 && closeTo(sl.hz(sl.hear(300)), 300), "in an uneven scale too");
  }
  auto run = [&](const char* id) { R.app->frame().cmds.run(id); R.settle(); return Tuning::of(tun()); };
  S->setTuning(fm::Value(), false); R.A->edited(true);
  const size_t s1 = steps();
  Tuning t = run("tuning.bayatiarabic");
  check(t.name == "Bayati (Arabic)" && t.root == S->value().get("prKey").get("root").num() && closeTo(t.at(2), 150) && steps() == s1 + 1, "a scale from the search starts on the song's key, one undo step");
  t = run("pitch.c528hz");
  check(t.name == "Bayati (Arabic)" && t.a4 > 440 && t.a4 < 480, "a special pitch keeps the scale");
  t = run("tuning.slendrogamelan");
  check(t.steps() == 5 && closeTo(t.hz(60 + t.root + 5), 2 * t.hz(60 + t.root)) && t.a4 > 440, "five notes lie on five keys one after the other, the pitch stays");
  t = run("tuning.sikah");
  check(t.root == 4 && closeTo(1200 * std::log2(t.hz(65) / t.hz(64)), 150) && closeTo(1200 * std::log2(t.hz(76) / t.hz(64)), 1200), "Sikah starts between two keys, always on E");
  t = run("tuning.slendrogamelan");
  auto find = [](const std::vector<ui::MenuItem>& m, const std::string& l) -> const ui::MenuItem* { for (auto& i : m) if (i.label == l) return &i; return nullptr; };
  const rest::TuningKeep keep = rest::tuningKeep(*R.app);
  std::vector<ui::MenuItem> m;
  rest::addTunings(m, R.A, keep);
  check(find(m, "Asia") && find(m, "Asia")->value == "Slendro (gamelan)" && find(m, "Arabic")->value.empty() && find(m, "Turkish") && find(m, "Persian") && !find(m, "My Tunings") && find(m, "Concert Pitch"), "the menu has groups, and the closed group names the scale in use");
  find(m, "Use for New Songs")->run();
  const fm::Value fresh = rest::withNewTuning(*R.app, fm::ObjBuilder().build());
  check(fm::equal(fresh.get("tun"), tun()), "a new song starts in the tuning picked for new songs");
  m.clear(); rest::addTunings(m, R.A, keep);
  check(find(m, "Use for New Songs")->checked, "and the menu shows it");
  find(m, "Use for New Songs")->run();
  check(rest::withNewTuning(*R.app, fm::ObjBuilder().build()).get("tun").isNull(), "off again: new songs are as usual");
  { Tuning own = Tuning::of(tun()); own.name = "Mine"; keep.set("tuning.mine", "[" + fm::json::toText(own.value()) + "]"); }
  m.clear(); rest::addTunings(m, R.A, keep);
  check(find(m, "My Tunings") && find(m, "My Tunings")->kids.size() == 3, "own tunings have their group");
  find(m, "My Tunings")->kids[0].run();
  check(Tuning::of(tun()).name == "Mine", "and one click puts one on");
  find(find(m, "My Tunings")->kids[2].kids, "Mine")->run();
  m.clear(); rest::addTunings(m, R.A, keep);
  check(!find(m, "My Tunings"), "deleted, the group is gone");
  std::vector<ui::MenuItem> none;
  if (R.A->pianoRoll()->moreKey) R.A->pianoRoll()->moreKey(none);
  check(none.size() == 2 && none[1].label == "Tuning", "the note editor's key menu ends with one quiet row");
  run("tuning.rastarabic");
  R.click("Preview"); R.settle(.7);
  check(R.findTop("Stop") && !R.findTop("Preview"), "Preview plays the scale, a second click stops it");
  R.shot("tuning_preview");
  R.settle(3);
  check(R.findTop("Preview") && !R.findTop("Stop"), "and it ends by itself");
  check(song::previewOf(Tuning::of(tun())) == std::vector<int>({0, 2, 4, 5, 7, 9, 11, 12}) && song::previewOf(song::readyTuning("Slendro (gamelan)")->make()).size() == 6, "it plays the scale's own notes, not every key");
  R.click("Rast (Arabic)"); R.settle(); R.shot("tuning_menu");
  R.click("Arabic"); R.settle(); R.shot("tuning_menu_east");
  R.closeAll();
}
