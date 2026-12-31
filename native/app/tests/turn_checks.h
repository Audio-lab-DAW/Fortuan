// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// One Bounce, where the clip turns around (Ilja's picks BN1 and BO1, 27 Dec 2026): song/turn.cpp, rest/bounce.cpp, the two arrows
// on the clip, the switches in the editors, the options box. Part of clip_menu_test.cpp (--only turn); its sound needs --engine.
#include "arrange/turn_mark.h"
#include "pianoroll/note_bars.h"
#include "edits.h"

files::Pcm songSound(Rig& R, double from, double to) {  // what is heard of the whole song
  files::Pcm out;
  song::Engine::BounceJob j;
  fs::create_directories(gOut + "/state");
  j.scene = R.S->sceneJson(48000, R.S->audioDir());
  j.out = gOut + "/song-" + fm::edits::newId() + ".wav";
  j.from = from;
  j.to = to;
  j.rate = 48000;
  bool done = false, ok = false;
  std::string why;
  R.A->engine().bounce(j, gOut + "/state", [&](bool o, std::string r) { done = true; ok = o; why = r; });
  R.until([&] { R.A->engine().poll(); return done; }, 60);
  std::string err;
  if (!ok || !files::readAudio(j.out, out, err)) check(false, "the song is recorded: " + why + err);
  std::error_code ec;
  fs::remove(j.out, ec);
  return out;
}
double level(const files::Pcm& a) {
  double s = 0;
  for (auto* c : {&a.L, &a.R}) for (float v : *c) s += v * v;
  return std::sqrt(s / std::max<size_t>(1, a.L.size() + a.R.size()));
}
double apart(const files::Pcm& a, const files::Pcm& b) {  // how loud the difference is beside a, dB
  files::Pcm d;
  for (int c = 0; c < 2; ++c) {
    const auto &x = c ? a.R : a.L, &y = c ? b.R : b.L;
    auto& o = c ? d.R : d.L;
    for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) o.push_back((i < x.size() ? x[i] : 0) - (i < y.size() ? y[i] : 0));
  }
  return 20 * std::log10(std::max(1e-9, level(d)) / std::max(1e-9, level(a)));
}

void testTurn(Rig& R) {
  song::Song*& S = R.S;
  auto steps = [&] { return S->history().undoSteps().size(); };
  auto wait = [&] { R.wait(); R.settle(); };
  auto pick = [&](std::vector<std::string> ids) { R.A->select(ids, false); R.settle(.05); };
  auto bounce = [&](std::vector<std::string> ids) { pick(ids); R.app->frame().cmds.run("edit.bounce"); wait(); };
  auto rect = [&](const std::string& id) { int t, c; return S->findClip(id, t, c) ? R.A->timeline()->clipRect(t, c) : SkRect::MakeEmpty(); };
  auto arrows = [&](const std::string& id) {  // a click on them
    const SkRect m = ui::TurnMark::of(*R.clip(id), rect(id)), w = R.A->timeline()->winRect();
    if (m.isEmpty()) { check(false, id + " has its two arrows"); return; }
    R.clickAt(w.left() + m.centerX(), w.top() + m.centerY());
    wait();
  };
  auto fresh = [&] {
    R.fresh();
    R.A->view().ppb = 40;
    R.A->view().x0 = 0;
    R.A->viewChanged();
    R.A->locate(60);
    R.app->frame().prefs.reset("bounce.sound");
    R.app->frame().prefs.reset("bounce.tail");
    R.settle();
  };
  auto notes = [&](const std::string& id) { return fm::json::toText(S->clipValue(id).get("notes")); };
  auto has = [&](const std::string& id, int p) { for (const auto& n : S->clipNotes(id)) if (n.p == p) return true; return false; };
  auto how = [&](int sound, bool tail) { rest::setBounceHow(*R.app, {sound, tail}); };

  // ---- the notes turn around
  fresh();
  const std::string before = fm::json::toText(S->value());
  const std::string was = notes("m1");
  const size_t n0 = steps(), tracks = S->tracks.size();
  check(!R.clip("m1")->turns && ui::TurnMark::of(*R.clip("m1"), rect("m1")).isEmpty(), "a clip that was never bounced has no arrows");
  pick({"m1"});
  R.app->key({true, false, Key::B, kPrimary});
  wait();
  const song::Clip* k = R.clip("m1");
  check(k && !k->midi && !k->buf.empty() && k->start == 0 && k->len == 4 && k->front && S->tracks.size() == tracks && S->tracks[2].clips.size() == 2, "Cmd+B: the clip is audio now, in its place on its track");
  check(S->tracks[2].clips[0].id == "m1", "it lies over and under the same clips as before");
  check(k && !k->mute && k->name == "Notes" && k->join == 0 && steps() == n0 + 1 && R.A->selected() == std::vector<std::string>{"m1"}, "same name, still selected, one undo step");
  if (gEngine && k) check(peak(S, k->buf) > .01, "and it sounds");
  const std::string buf = k ? k->buf : "";
  R.shot("turn_bounced");
  arrows("m1");
  check(R.clip("m1")->midi && notes("m1") == was && !R.clip("m1")->front && R.clip("m1")->turns, "a click on the two arrows: the notes are back, as they were");
  R.shot("turn_notes");
  arrows("m1");
  check(!R.clip("m1")->midi && R.clip("m1")->buf == buf && steps() == n0 + 3, "again: the same audio, nothing was bounced anew");
  S->undo(); S->undo(); S->undo();
  R.A->edited(true);
  R.settle();
  check(notes("m1") == was && !R.clip("m1")->turns && fm::equal(S->value().get("tracks"), [&] { Value v; std::string e; fm::json::read(before, v, e); return v; }().get("tracks")), "three times Undo: the song as it was");

  // ---- notes changed behind it
  fresh();
  bounce({"m1"});
  const std::string first = R.clip("m1")->buf;
  arrows("m1");
  { auto ns = S->clipNotes("m1"); ns[0].p += 12; S->setClipNotes("m1", ns, false, "Transpose"); R.A->edited(true); R.settle(); }
  arrows("m1");
  check(!R.clip("m1")->midi && R.clip("m1")->buf != first && !R.clip("m1")->buf.empty(), "notes that were changed are bounced again when it turns");
  arrows("m1");
  check(has("m1", 69) && !has("m1", 57 + 24) && S->sidesOf("m1").levels == 2, "and the changed notes are behind it, two sides as before");

  // ---- cut and moved while the audio is in front
  fresh();
  bounce({"m1"});
  S->splitClips({"m1"}, 2);
  R.A->edited(true);
  R.settle();
  check(S->tracks[2].clips.size() == 3, "the bounced clip is cut in two");
  std::string left, right;
  for (const song::Clip& c : S->tracks[2].clips) if (c.start == 0) left = c.id; else if (c.start == 2) right = c.id;
  rest::turnClipsTo(*R.app, {left, right}, 0);
  wait();
  {
    const song::Clip *a = nullptr, *b = nullptr;
    for (const song::Clip& c : S->tracks[2].clips) if (c.start == 0) a = &c; else if (c.start == 2) b = &c;
    check(a && b && a->midi && b->midi && a->len == 2 && b->len == 2 && std::fabs(b->off - 2) < 1e-6 && notes(b->id) == was, "both halves turn back to their half of the notes");
  }

  // ---- a repeated clip is one
  fresh();
  S->deleteClips({"m2"});
  S->repeatClip("m1", 12, false);
  R.A->edited(true);
  R.settle();
  const size_t reps = S->tracks[2].clips.size();
  bounce({"m1"});
  check(reps >= 3 && S->tracks[2].clips.size() == 1 && S->tracks[2].clips[0].len == 4.0 * reps && !S->tracks[2].clips[0].midi, "a repeated clip becomes one long audio clip (" + std::to_string(reps) + " repeats, " + std::to_string(S->tracks[2].clips.size()) + " clips)");
  arrows("m1");
  { bool chain = S->tracks[2].clips.size() == reps; for (const song::Clip& c : S->tracks[2].clips) chain &= c.midi && c.chain >= 0 && c.chain == S->tracks[2].clips[0].chain; check(chain, "turned back it is the repeated clip again"); }

  // ---- linked copies, and copies of a turned clip
  fresh();
  S->deleteClips({"m2"});
  { const auto made = S->duplicateClips({"m1"}); check(!made.empty() && S->linkClips({"m1"}, made), "a linked copy"); }
  R.A->edited(true);
  R.settle();
  std::string twin;
  for (const song::Clip& c : S->tracks[2].clips) if (c.id != "m1") twin = c.id;
  bounce({"m1"});
  check(R.clip(twin) && R.clip(twin)->midi && !R.clip("m1")->midi, "a linked copy turns alone");
  { auto ns = S->clipNotes(twin); ns[0].p = 72; S->setClipNotes(twin, ns, false, "Transpose"); R.A->edited(true); R.settle(); }
  arrows("m1");
  check(R.clip("m1")->midi && has("m1", 72), "turned back it has the notes its copy has by now");

  // ---- more than one at once, a track, an audio clip
  fresh();
  { const size_t s = steps();
    bounce({"c1", "m1", "m2"});
    check(!R.clip("m1")->midi && !R.clip("m2")->midi && R.clip("c1")->front && steps() == s + 1 && R.A->selected().size() == 3, "three clips on two tracks: each turns, one undo step"); }
  check(!S->sidesOf("c1").notes && S->sidesOf("c1").levels == 2 && R.clip("c1")->buf != "b1", "an audio clip keeps the editable one behind it");
  rest::turnClipsTo(*R.app, {"c1", "m1", "m2"}, rest::kTurnOver);
  wait();
  check(R.clip("c1")->buf == "b1" && R.clip("m1")->midi && R.clip("m2")->midi, "all three turn back together");
  fresh();
  pick({});
  R.A->selectTrack(2);
  R.app->frame().cmds.run("edit.bounce");
  wait();
  check(!R.clip("m1")->midi && !R.clip("m2")->midi && R.clip("c1")->buf == "b1" && S->tracks.size() == tracks, "a selected track: all its clips turn, no new track");
  S->lockClips({"c3"}, true);
  R.A->edited(true);
  bounce({"c3"});
  check(R.clip("c3")->buf == "b1", "a locked clip stays as it is");

  // ---- the options box
  fresh();
  pick({"m1"});
  R.app->frame().cmds.run("clip.bounce");
  R.settle();
  check(R.findTop("Instrument only") && R.findTop("With effects") && R.findTop("With fader") && R.findTop("Let it ring out") && R.clip("m1")->midi, "Bounce options: Sound and Tail, nothing is bounced yet");
  R.shot("turn_box");
  R.click("With effects");
  check(rest::bounceHow(*R.app).sound == 1, "With effects is kept for the next bounce");
  R.click("Bounce");
  wait();
  check(R.clip("m1")->join == 1 && !R.findTop("With effects"), "its Bounce button bounces with them and closes the box");

  // ---- the switches in the editors
  arrows("m1");
  R.A->pianoRoll()->openClip("m1");
  R.settle(.6);
  auto key = [&](const char* t) { ui::View* v = R.find(R.app->ui().root(), t); if (!v) v = R.findTop(t); if (!v) { check(false, std::string("a key ") + t); return; } const SkRect r = v->winRect(); R.clickAt(r.centerX(), r.centerY()); wait(); R.settle(.6); };
  R.shot("turn_note_editor");
  key("Audio");
  check(!R.clip("m1")->midi && !R.A->pianoRoll()->isOpen() && R.A->editingAudio() && R.A->audioBar()->clipId() == "m1", "Notes | Audio in the note editor: the audio, in its own editor");
  R.shot("turn_audio_editor");
  key("Notes");
  check(R.clip("m1")->midi && R.A->pianoRoll()->isOpen() && !R.A->editingAudio(), "and back to the notes");
  R.A->pianoRoll()->close();
  R.settle();
  R.A->audioBar()->open("c1");
  R.settle(.6);
  key("Bounce");
  check(R.clip("c1")->front && R.A->audioBar()->clipId() == "c1", "Bounce in the audio editor stays in the clip");
  key("Bounce");
  check(S->sidesOf("c1").levels == 3 && S->sidesOf("c1").at == 2, "bounced twice: three sides");
  R.shot("turn_three_sides");
  key("Editable");
  check(R.clip("c1")->buf == "b1", "Editable: the first one");
  key("Bounced 2");
  check(S->sidesOf("c1").at == 2, "Bounced 2: the newest again");
  R.A->audioBar()->close();
  R.settle();

  // ---- saved and opened
  {
    const std::string file = gOut + "/turned.421";
    std::string err;
    rest::turnClipsTo(*R.app, {"c1"}, 0);  // one with its audio behind, one with it in front
    bounce({"m2"});
    const std::string mine = R.clip("m2")->buf, behind = std::string(S->clipValue("c1").get("fwd").get("c").get("buf").str());
    song::Song again;
    check(S->saveCopy(file, err, false) && again.open(file, err), "saved and opened again " + err);
    check(again.sidesOf("m2").levels == 2 && again.sidesOf("m2").at == 1 && again.sidesOf("c1").levels == 3 && again.sidesOf("c1").at == 0, "every side is still there");
    check(again.audio.count(mine) && again.audio.count(behind), "with its audio, also what is behind");
    check(again.turnClips({{"c1", 2}, {"m2", 0}}, "Turn") && again.sidesOf("c1").at == 2 && again.sidesOf("m2").at == 0, "and they turn");
  }

  // ---- onto another track, a frozen track
  fresh();
  how(1, true);
  bounce({"m1"});
  check(R.clip("m1")->join == 1, "bounced with effects");
  S->moveClips({{"m1", 0, 1}}, false, false);
  R.A->edited(true);
  R.settle();
  { int t = -1; const song::Clip* c = R.clip("m1", &t); check(c && t == 1 && c->join == 0, "on another track it goes through that track's effects"); }

  // ---- the song's key
  fresh();
  bounce({"m1"});
  S->moveKey({{"t3", 2}}, 2, false);
  R.A->edited(true);
  R.settle();
  check(S->clipValue("m1").get("cd").get("st").isNum() && S->clipValue("m1").get("cd").get("st").num() == 2, "another song key: bounced notes move as audio");
  arrows("m1");
  check(has("m1", 59) && !has("m1", 57), "and the notes behind them moved too");
  arrows("m1");
  check(!R.clip("m1")->midi && !S->clipValue("m1").get("cd").get("st").isNum(), "turned again the audio is new and not moved twice");

  // ---- what is heard stays the same
  if (gEngine) {
    for (int snd = 0; snd < 3; ++snd) {
      fresh();
      S->deleteClips({"c1", "c2", "c3", "c4"});
      S->addFx(2, dev::newFx(*dev::Catalog::get().fx("mband"), "fxturn"));
      S->setTrackValue(2, "vol", .5, false);
      S->setTrackValue(2, "pan", -.4, false);
      R.A->edited(true);
      R.settle(1);
      const files::Pcm a = songSound(R, 0, 20), a2 = songSound(R, 0, 20);
      how(snd, true);
      bounce({"m1", "m2"});
      const files::Pcm b = songSound(R, 0, 20);
      const double d = apart(a, b), own = apart(a, a2);
      check(level(a) > .001 && d < std::max(-40.0, own + 6), std::string(rest::bounceSound(snd, true)) + ": the song sounds as before (" + std::to_string(d) + " dB, two recordings of it " + std::to_string(own) + ")");
      check(R.clip("m1")->join == snd, "and the clip says so");
      if (snd) {  // and the check would hear it if the effects or the fader came twice
        S->editClip("m1", "test", [](Value& v) { v = fm::objWithout(v, fm::key("join")); return true; });
        S->editClip("m2", "test", [](Value& v) { v = fm::objWithout(v, fm::key("join")); return true; });
        check(apart(a, songSound(R, 0, 20)) > -30, "twice through them would sound different");
      }
    }
    // the tail: over before the end when it may not ring
    fresh();
    how(0, false);
    bounce({"m2"});
    const double dry = S->clipValue("m2").get("dur").num();
    fresh();
    how(0, true);
    bounce({"m2"});
    check(dry < 2.01 && S->clipValue("m2").get("dur").num() >= dry, "Tail: only when it may ring out (" + std::to_string(dry) + " s, " + std::to_string(S->clipValue("m2").get("dur").num()) + " s)");
  }
  R.closeAll();
}
