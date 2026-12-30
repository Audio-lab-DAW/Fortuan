// Own tunings (song/tuning.h, rest/tuning_window.h): included by clip_menu_test.cpp, --only tuning.
#pragma once

void testTuning(Rig& R) {
  using song::Tuning;
  keySong(R);
  song::Song*& S = R.S;
  const auto near = [](double a, double b) { return std::fabs(a - b) < 0.01; };
  const auto steps = [&] { return S->history().undoSteps().size(); };
  const auto tun = [&] { return S->value().get("tun"); };
  const auto text = [&](const char* id) {  // what the engine is told about a track
    const fm::Value l = S->sceneLive(48000, "").get("tracks");
    for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").str() == id) return std::string(l.at(i).get("inst").get("tun").str());
    return std::string("no such track");
  };
  const std::string plain = fm::json::toText(S->sceneLive(48000, "")), file0 = fm::json::toText(S->value());
  check(plain.find("\"tun\"") == std::string::npos && tun().isNull(), "a song without a tuning keeps nothing and tells the engine nothing");

  // Scala files
  { Tuning t = Tuning::equal();
    std::string err;
    check(t.readScala("! just.scl\r\n!\r\nFive limit\r\n 7\r\n!\r\n 9/8\r\n 5/4 a third\r\n 498.045\r\n 3/2\r\n 5/3\r\n 15/8\r\n 2\r\n", "just", err) && t.steps() == 7 && near(t.at(1), 203.91) && near(t.at(2), 386.314) && near(t.at(3), 498.045) && near(t.round(), 1200),
          "a Scala file reads: ratios, cents, a whole number, comments, Windows line ends (" + err + ")");
    Tuning u = Tuning::equal();
    check(u.readScala(t.scala(), "x", err) && u.steps() == 7 && near(u.at(2), t.at(2)) && u.name == t.name, "and one we wrote reads the same");
    const Tuning was = u;
    int bad = 0;
    for (const char* s : {"", "Name only", "Name\n3\n9/8\n5/4\n", "Name\n0\n", "Name\n2\n1/0\n2/1\n", "Name\n2\nabc\n2/1\n", "Name\n99999\n100.0\n", "Name\n-4\n"}) bad += !u.readScala(s, "x", err) && !err.empty();
    check(bad == 8 && fm::equal(u.value(), was.value()), "a broken file is refused with a reason, and changes nothing (" + std::to_string(bad) + " of 8)");
    bool all = song::readyTunings().size() >= 10;
    for (auto& r : song::readyTunings()) { const Tuning x = r.make(); Tuning y = Tuning::equal(); all = all && x.steps() > 0 && x.name == r.name && y.readScala(x.scala(), "x", err) && y.steps() == x.steps() && near(y.round(), x.round()); }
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
  check(near(Tuning::of(tun()).at(4), 390), "dragged down, the key is lower while the hand is still on it: " + std::to_string(Tuning::of(tun()).at(4)));
  R.at(PointerEvent::Move, x, y + 8.4f);
  R.at(PointerEvent::Up, x, y + 8.4f);
  R.settle();
  check(near(Tuning::of(tun()).at(4), 386) && steps() == s0 + 1 && S->undoLabel() == "Tuning", "the drag is one undo step, in whole cents");
  check(R.findTop("E: 14 cents lower"), "the window says where the key is");
  R.shot("tuning_drag");
  check(!text("l").empty() && text("l") == text("m") && text("l").substr(0, 3) == "60 ", "every instrument track hears of it: " + text("l"));
  // saved and opened again
  { std::string err;
    const std::string file = R.dir + "/tuning.421";
    check(S->saveCopy(file, err), "save: " + err);
    song::Song b;
    check(b.open(file, err) && fm::equal(b.value().get("tun"), tun()), "a saved song opens with its tuning"); }
  S->undo(); R.A->edited(true); R.settle();
  check(fm::json::toText(S->value()) == file0 && fm::json::toText(S->sceneLive(48000, "")) == plain && !R.findTop("E: 14 cents lower"), "one Undo and the song is as it was, letter for letter");
  S->redo(); R.A->edited(true); R.settle();
  check(near(Tuning::of(tun()).at(4), 386), "Redo");
  // never past its neighbour
  R.at(PointerEvent::Down, x, y); R.at(PointerEvent::Move, x, y + 400); R.at(PointerEvent::Up, x, y + 400); R.settle();
  check(near(Tuning::of(tun()).at(4), 300), "a key stops at its neighbour");
  // files through the window
  auto* W = static_cast<rest::TuningWindow*>(rest::findSheet("tuning"));
  if (!W) { check(false, "the open window is found by its name"); return; }
  const std::string scl = R.dir + "/own.scl";
  check(W->saveFile(R.dir + "/own") && fs::exists(scl), "saved as a Scala file, with its ending");
  R.click("Reset"); R.settle();
  check(tun().isNull(), "Reset: the usual tuning, and the song keeps nothing");
  R.app->filesDropped({scl}, 0, 0); R.settle();
  check(near(Tuning::of(tun()).at(4), 300), "a scale file dropped on the window's app loads");
  { std::ofstream f(R.dir + "/bad.scl"); f << "no scale\n"; }
  const fm::Value was = tun();
  check(!W->loadFile(R.dir + "/bad.scl") && !W->loadFile(R.dir + "/none.scl") && fm::equal(tun(), was), "a file that is no scale changes nothing");
  { Tuning t = song::readyTunings()[8].make(); S->setTuning(t.value(), false); R.A->edited(true); R.settle(); R.shot("tuning_many"); }
  { Tuning t = song::readyTunings()[1].make(); t.root = 2; t.a4 = 432; S->setTuning(t.value(), false); R.A->edited(true); R.settle(); R.shot("tuning_pure"); }
  R.closeAll();
}
