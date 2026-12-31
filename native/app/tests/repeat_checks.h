// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the checks of a repeated clip in the hand (arrange/clip_repeats.cpp, song/repeats.cpp): its ends, its first seam,
// the room without notes, the count, the clip beside it, cuts and the double-click. Part of clip_menu_test.cpp (--only repeats).
#pragma once
#include "song/arrange_range.h"

void testRepeats(Rig& R) {
  auto same = [](double a, double b) { return std::fabs(a - b) < 1e-5; };
  auto song = [&] { return fm::json::toText(R.S->value()); };
  auto undo = [&] { R.S->undo(); R.A->edited(true); R.settle(.1); };
  const float ppb = 20;
  auto grid = [&](const char* step) { R.app->frame().prefs.set("arrange.snap", frame::Json(std::string(step))); R.settle(.1); };
  auto start = [&] {
    R.fresh();
    grid("1/4");
    R.A->view().ppb = ppb;
    R.A->view().x0 = 0;
    R.A->view().y0 = 0;
    R.A->edited(true);
    R.A->locate(58);  // the playhead's line can be grabbed: away with it
    R.settle(.1);
  };
  // the repeats of a clip as "start+length@offset ..."
  auto laid = [&](const std::string& id) {
    std::string s;
    char b[64];
    for (const std::string& q : R.S->chainOf(id)) {
      const song::Clip* c = R.clip(q);
      std::snprintf(b, sizeof b, "%s%g+%g@%g", s.empty() ? "" : " ", std::round(c->start * 1000) / 1000, std::round(c->len * 1000) / 1000, std::round(c->off * 1000) / 1000);
      s += b;
    }
    return s;
  };
  auto is = [&](const std::string& id, const std::string& want, const std::string& what) { const std::string got = laid(id); check(got == want, what + (got == want ? "" : " (" + got + ", not " + want + ")")); };
  auto rect = [&](const std::string& id) { int t = 0, i = 0; R.S->findClip(id, t, i); return R.A->timeline()->clipWinRect(t, i); };
  // the clips of a track in time order
  auto on = [&](int t) {
    std::vector<const song::Clip*> v;
    for (const song::Clip& c : R.S->tracks[(size_t)t].clips) v.push_back(&c);
    std::sort(v.begin(), v.end(), [](auto a, auto b) { return a->start < b->start; });
    return v;
  };
  auto pull = [&](const std::string& id, double a, double b) {  // repeats from a to b, without the mouse
    song::Song::Repeats r;
    check(R.S->openRepeats(id, r) && R.S->layRepeats(r, a, b, false), "repeats laid");
    R.A->edited(true);
    R.A->select({}, false);
    R.settle(.1);
  };
  enum Part { Corner, Edge, SeamLine };
  auto grab = [&](const std::string& id, Part part, bool left) {
    const std::vector<std::string> ch = R.S->chainOf(id);
    const SkRect r = rect(part == SeamLine ? ch.front() : left ? ch.front() : ch.back());
    const float x = part == SeamLine ? r.right() - 1 : left ? r.left() + 2 : r.right() - 2;
    return SkPoint{x, part == Corner ? r.top() + 4 : r.bottom() - 10};
  };
  std::function<void()> held;
  auto drag = [&](SkPoint p, float dx, uint32_t mods = 0) {
    R.at(PointerEvent::Move, p.x(), p.y());
    R.at(PointerEvent::Down, p.x(), p.y(), 0, 1, mods & ~kPrimary);
    for (float k : {.3f, 1.4f, 1.f}) { R.at(PointerEvent::Move, p.x() + dx * k, p.y(), 0, 1, mods); R.frame(); }
    if (held) held();
    R.at(PointerEvent::Up, p.x() + dx, p.y(), 0, 1, mods);
    R.settle(.1);
  };
  auto twice = [&](SkPoint p) {
    R.clickAt(p.x(), p.y());
    R.clickAt(p.x(), p.y(), 0, 2);
    R.settle(.1);
  };
  auto away = [&] { const SkRect w = R.A->timeline()->winRect(); R.at(PointerEvent::Move, w.right() - 30, w.bottom() - 6); R.settle(.1); };
  auto pixels = [&] {
    R.app->ui().invalidateAll();
    R.now += 1 / 60.0;
    R.app->draw(R.surf->getCanvas(), R.W, R.H, 1, R.now, true);
    SkPixmap pm;
    R.surf->peekPixels(&pm);
    return pm;
  };
  using Z = ui::ArrHit;
  auto zone = [&](SkPoint p) { const SkRect w = R.A->timeline()->winRect(); return R.A->timeline()->hitAt({p.x() - w.left(), p.y() - w.top()}); };

  // ---- EN1, SN1: the edge below the corner pulls repeats too, on the grid and at whole repeats
  start();
  R.S->deleteClips({"m2"});
  pull("m1", 0, 10);
  is("m1", "0+4@0 4+4@0 8+2@0", "two and a half repeats");
  std::string was = song();
  for (const Part part : {Edge, Corner}) {
    const std::string at = part == Edge ? "the edge: " : "the corner: ";
    drag(grab("m1", part, false), 3 * ppb);
    is("m1", "0+4@0 4+4@0 8+4@0 12+1@0", at + "the end goes three beats, every repeat keeps its length");
    check(R.A->sel.size() == 4, at + "the whole clip is selected");
    undo();
    check(song() == was, at + "one undo step");
    drag(grab("m1", part, false), 1.55f * ppb);
    is("m1", "0+4@0 4+4@0 8+4@0", at + "within 12 points of a whole repeat it catches");
    undo();
    drag(grab("m1", part, false), 1.55f * ppb, kAlt);
    is("m1", "0+4@0 4+4@0 8+3.55@0", at + "Alt: free, nothing catches");
    undo();
    drag(grab("m1", part, false), 1.55f * ppb, kPrimary);
    is("m1", "0+4@0 4+4@0 8+3.55@0", at + "Cmd / Ctrl in the drag: the same");
    undo();
    drag(grab("m1", part, false), -7 * ppb);
    is("m1", "0+3@0", at + "pushed in, the repeats drop away");
    check(R.clip("m1")->rg.empty(), at + "one piece alone is a plain clip");
    undo();
  }
  grid("bar");
  drag(grab("m1", Edge, false), 1.5f * ppb);
  is("m1", "0+4@0 4+4@0 8+4@0", "a whole repeat");
  undo();
  R.S->moveClips({{R.S->chainOf("m1")[0], 9, -1}, {R.S->chainOf("m1")[1], 13, -1}, {R.S->chainOf("m1")[2], 17, -1}}, false, false);
  R.A->edited(true);
  was = song();
  drag(grab("m1", Edge, false), 1.8f * ppb);
  is("m1", "9+4@0 13+4@0 17+4@0", "a whole repeat catches between two lines of the grid (4 beats)");
  undo();
  grid("1/4");
  drag(grab("m1", Edge, true), -2 * ppb);
  is("m1", "7+2@2 9+4@0 13+4@0 17+2@0", "the left edge pulls repeats out to the left, the first one cut in step");
  undo();
  drag(grab("m1", Edge, true), -3.6f * ppb);
  is("m1", "5+4@0 9+4@0 13+4@0 17+2@0", "and catches a whole one there");
  undo();
  check(song() == was, "undone");

  // a plain clip's lower edge is as before
  start();
  drag(grab("m2", Edge, false), 3 * ppb);
  is("m2", "8+7@0", "a plain clip's lower edge makes it longer, no repeats");
  undo();
  drag(grab("m2", Edge, true), 1 * ppb);
  is("m2", "9+3@1", "and its left edge moves the start");
  // several selected clips: the end of the repeated one moves by the same amount and stops at its own neighbour
  start();
  R.S->moveClips({{"m2", 17, -1}}, false, false);
  pull("m1", 0, 10);
  was = song();
  R.A->select({"c3", "m1"}, false);
  drag(grab("c3", Edge, false), 1 * ppb);
  is("c3", "8+5@2", "a selected plain clip gets longer");
  is("m1", "0+4@0 4+4@0 8+3@0", "the end of a selected repeated clip moves by the same beat, no repeat gets longer");
  undo();
  check(song() == was, "one undo step for both");
  R.A->select({"c4", "m1"}, false);
  drag(grab("m1", Edge, false), 5 * ppb);
  is("m1", "0+4@0 4+4@0 8+4@0 12+3@0", "pulled at the repeated one");
  is("c4", "12+8@0", "the other stops at its own limit: its recording is used up");
  check(R.A->sel.size() == 5, "all its repeats are selected (" + std::to_string(R.A->sel.size()) + ")");
  undo();
  R.A->select({"c4", "m1"}, false);
  drag(grab("c4", Edge, false), -2 * ppb);
  is("m1", "0+4@0 4+4@0", "and shorter");
  is("c4", "12+6@0", "with the other");
  undo();
  R.A->select({"c4", "m1"}, false);
  drag(grab("m1", Edge, false), 9 * ppb);
  is("m1", "0+4@0 4+4@0 8+4@0 12+4@0 16+1@0", "it stops at the clip beside it");
  undo();

  // ---- SM1: the first seam
  start();
  R.S->deleteClips({"m2"});
  pull("m1", 0, 14);
  was = song();
  {
    const SkPoint p = grab("m1", SeamLine, false);
    const std::vector<std::string> ch = R.S->chainOf("m1");
    const SkRect f = rect(ch[0]), s = rect(ch[1]);
    check(zone(p).zone == Z::Seam && zone({f.right() + 2, p.y()}).zone == Z::Seam && zone({f.right() + 2, p.y()}).clipId == ch[0], "the first seam is a handle, from both sides");
    check(zone({s.right() - 1, p.y()}).zone == Z::Body && zone({f.right() - 1, f.top() + 6}).zone == Z::Body, "the other seams and the name strip are not");
    check(zone({f.right() - 9, p.y()}).zone == Z::Body, "nor what is beside it");
    const SkRect w = R.A->timeline()->winRect();
    check(R.A->timeline()->cursorAt({p.x() - w.left(), p.y() - w.top()}, 0) == Cursor::SizeH, "its cursor points both ways");
    check(R.A->timeline()->hintAt({p.x() - w.left(), p.y() - w.top()}).find("every repeat longer or shorter") != std::string::npos, "and the hint says what it does");
    away();
    auto line = [&] { const SkPixmap pm = pixels(); std::vector<SkColor> v; for (int x = -2; x < 5; ++x) v.push_back(pm.getColor(int(f.right()) + x, int(p.y() - 8))); return v; };
    const auto off = line();
    R.at(PointerEvent::Move, p.x(), p.y());
    R.settle(.3);
    const auto lit = line();
    check(off != lit, "it lights up under the pointer");
    R.shot("repeats_seam");
  }
  drag(grab("m1", SeamLine, false), 1 * ppb);
  is("m1", "0+5@0 5+5@0 10+4@0", "pulled by a beat: every repeat is longer, the clip's start and end stay");
  check(R.clip("m1")->rgL == 5 && R.A->sel.size() == 3, "one repeat is five beats now");
  undo();
  check(song() == was, "one undo step for the seam");
  drag(grab("m1", SeamLine, false), -2 * ppb);
  is("m1", "0+2@0 2+2@0 4+2@0 6+2@0 8+2@0 10+2@0 12+2@0", "pushed in: shorter repeats, more of them");
  undo();
  drag(grab("m1", SeamLine, false), -9 * ppb);
  check(same(R.clip("m1")->len, 1) && R.S->chainOf("m1").size() == 14, "never shorter than a step of the grid");
  undo();
  drag(grab("m1", SeamLine, false), 1.3f * ppb, kAlt);
  check(same(R.clip("m1")->len, 5.3) && same(R.clip(R.S->chainOf("m1").back())->start, 10.6), "free with Alt");
  undo();
  drag(grab("m1", SeamLine, false), 1.3f * ppb, kPrimary);
  check(same(R.clip("m1")->len, 5.3), "free with Cmd / Ctrl in the drag");
  undo();
  {  // the other seams still move the clip
    const SkRect r = rect(R.S->chainOf("m1")[1]);
    drag({r.right() - 1, r.bottom() - 10}, 2 * ppb);
    is("m1", "2+4@0 6+4@0 10+4@0 14+2@0", "a drag at another seam moves the clip");
    undo();
  }
  pull("m1", 3, 14);
  is("m1", "3+1@3 4+4@0 8+4@0 12+2@0", "the first repeat cut");
  drag(grab("m1", SeamLine, false), 1 * ppb);
  is("m1", "3+2@3 5+5@0 10+4@0", "with a cut first repeat the length counts from where the whole one would begin");
  undo();
  drag(grab("m1", SeamLine, false), -6 * ppb);
  is("m1", "3+1@3 4+4@0 8+4@0 12+2@0", "and the first repeat never goes out of sight");
  // audio: not past the end of the recording
  start();
  R.S->deleteClips({"c4"});
  R.S->setClipEdges("c2", 0, 6, false);
  pull("c2", 0, 20);
  drag(grab("c2", SeamLine, false), 5 * ppb);
  is("c2", "0+8@0 8+8@0 16+4@0", "a repeat of a recording ends with the recording");
  undo();
  R.S->lockClips({"c2"}, true);
  R.A->edited(true);
  was = song();
  drag(grab("c2", SeamLine, false), 1 * ppb);
  drag(grab("c2", Edge, false), 3 * ppb);
  drag(grab("c2", Corner, false), 3 * ppb);
  twice(grab("c2", Edge, false));
  check(song() == was, "a locked clip stays as it is: seam, edge, corner and double-click");
  R.closeAll();

  // ---- EM2: room without notes shows, and the end of the notes catches
  start();
  R.S->deleteClips({"m2"});
  check(R.S->notesSpan(*R.clip("m1")) == std::pair<double, double>(0, 4) && R.S->notesSpan(*R.clip("c1")) == std::pair<double, double>(0, 0), "the notes end with their bar, a recording has none");
  auto look = [&](double beat) {  // how many colours the body has around a beat, low in the clip, and how light it is
    int t = 0, i = 0;
    R.S->findClip("m1", t, i);
    const SkRect r = R.A->timeline()->clipWinRect(t, i);
    const float x0 = R.A->timeline()->winRect().left() + float(beat * ppb);
    const SkPixmap pm = pixels();
    std::set<SkColor> s;
    double sum = 0;
    int n = 0;
    for (int y = int(r.bottom()) - 12; y < int(r.bottom()) - 6; ++y) for (int x = int(x0) + 3; x < int(x0) + 17; ++x) { const SkColor c = pm.getColor(x, y); s.insert(c); sum += SkColorGetR(c) + SkColorGetG(c) + SkColorGetB(c); ++n; }
    return std::pair<int, double>((int)s.size(), sum / n);
  };
  away();
  R.S->setClipEdges("m1", 0, 8, false);
  R.A->edited(true);
  R.A->select({}, false);
  const auto plain = look(5);
  pull("m1", 0, 20);
  away();
  const auto empty = look(5), again = look(13);
  R.shot("repeats_empty");
  check(plain.first == 1, "a plain clip shows no hatch (" + std::to_string(plain.first) + " colours)");
  check(empty.first > 1 && again.first > 1 && empty.second < plain.second, "after its notes each repeat is hatched and darker (" + std::to_string(empty.first) + " colours)");
  {
    song::Song::Slip s;
    check(R.S->openSlip({"m1"}, s) && R.S->slipClips(s, 2, false), "its notes two beats later");
    R.A->edited(true);
    R.settle(.1);
    const auto before = look(0), then = look(2.2);
    check(before.first > 1 && then.first == 1 && same(R.clip("m1")->off, -2), "room before the notes is hatched too (" + std::to_string(before.first) + ", " + std::to_string(then.first) + ")");
    undo();
  }
  {
    const auto n = R.S->clipNotes("m1");
    R.S->setClipNotes("m1", {}, false, "Edit notes");
    R.A->edited(true);
    R.settle(.1);
    check(look(5).first == 1 && look(1).first == 1, "a clip without notes is not hatched");
    undo();
    check(n.size() == R.S->clipNotes("m1").size(), "its notes are back");
  }
  drag(grab("m1", SeamLine, false), -3.6f * ppb);
  is("m1", "0+4@0 4+4@0 8+4@0 12+4@0 16+4@0", "the seam catches at the end of the notes (8 points away)");
  undo();
  R.S->setClipNotes("m1", {{0, 2, .8, 60}}, false, "Edit notes");
  grid("2bar");
  R.A->edited(true);
  drag(grab("m1", SeamLine, false), -3.6f * ppb);
  check(same(R.clip("m1")->len, 4), "also between two lines of the grid (" + std::to_string(R.clip("m1")->len) + ")");
  undo();
  drag(grab("m1", SeamLine, false), -3.6f * ppb, kAlt);
  check(same(R.clip("m1")->len, 4.4), "not when it goes freely (" + std::to_string(R.clip("m1")->len) + ")");
  start();
  R.S->setClipEdges("m2", 8, 7, false);
  grid("2bar");
  R.A->edited(true);
  drag(grab("m2", Edge, false), -2.7f * ppb);
  is("m2", "8+4@0", "a plain clip's lower edge catches there as well");
  undo();
  drag(grab("m2", Edge, false), -2.7f * ppb, kAlt);
  check(R.clip("m2")->len > 4.1, "not with Alt");

  // ---- CN2: whole counts and a cut end
  start();
  R.S->deleteClips({"m2"});
  pull("m1", 0, 9);
  away();
  {
    // the ground comes through between the teeth, on the whole end it does not
    auto steps = [&](bool right) {
      const std::vector<std::string> ch = R.S->chainOf("m1");
      const SkRect r = rect(right ? ch.back() : ch.front());
      const SkPixmap pm = pixels();
      const int x = right ? int(r.right()) - 2 : int(r.left()) + 2, y0 = int(r.top()) + 18, y1 = int(r.bottom()) - 3;
      const SkColor ground = pm.getColor(right ? int(r.right()) + 12 : std::max(0, int(r.left()) - 12), y1);
      int n = 0;
      bool in = false;
      for (int y = y0; y < y1; ++y) {
        const SkColor c = pm.getColor(x, y);
        const int d = std::abs((int)SkColorGetR(c) - (int)SkColorGetR(ground)) + std::abs((int)SkColorGetG(c) - (int)SkColorGetG(ground)) + std::abs((int)SkColorGetB(c) - (int)SkColorGetB(ground));
        if ((d < 24) != in) { in = !in; n += in; }
      }
      return n;
    };
    const int cut = steps(true);
    R.A->select({"m1"}, false);
    R.shot("repeats_cut_end");
    R.A->select({}, false);
    pull("m1", 0, 12);
    away();
    const int whole = steps(true);
    check(cut >= 3 && whole <= 1, "a cut last repeat has a toothed end, a whole one has not (" + std::to_string(cut) + ", " + std::to_string(whole) + ")");
    R.S->moveClips({{R.S->chainOf("m1")[0], 8, -1}, {R.S->chainOf("m1")[1], 12, -1}, {R.S->chainOf("m1")[2], 16, -1}}, false, false);
    pull("m1", 6, 20);
    away();
    check(steps(false) >= 3 && steps(true) <= 1, "and so has a cut first one on the left (" + std::to_string(steps(false)) + ", " + std::to_string(steps(true)) + ")");
  }
  // (the letters themselves are pictures: "repeats_box_*" shows the box beside the pointer)
  start();
  R.S->deleteClips({"m2"});
  held = [&] { R.shot("repeats_box_plain"); };
  drag(grab("m1", Edge, false), 1 * ppb);
  undo();
  held = [&] { R.shot("repeats_box_pull"); };
  drag(grab("m1", Corner, false), 5 * ppb);
  held = [&] { R.shot("repeats_box_seam"); };
  drag(grab("m1", SeamLine, false), 1 * ppb);
  held = nullptr;

  // ---- NB1: a clip in the way
  start();
  R.S->moveClips({{"m2", 14, -1}, {"m1", 6, -1}}, false, false);
  R.A->edited(true);
  drag(grab("m1", Corner, false), 12 * ppb);
  is("m1", "6+4@0 10+4@0", "pulled out to the right it stops where the next clip begins");
  drag(grab("m2", Corner, true), -9 * ppb);
  is("m2", "14+4@0", "no room to the left");
  R.S->moveClips({{"m2", 17, -1}}, false, false);
  R.A->edited(true);
  drag(grab("m2", Corner, true), -9 * ppb);
  is("m2", "14+3@1 17+4@0", "to the left it stops where the clip before it ends");
  drag(grab("m1", Edge, true), -30 * ppb);
  is("m1", "0+2@2 2+4@0 6+4@0 10+4@0", "and at the song's start");
  drag(grab("m1", Edge, false), 30 * ppb, kAlt);
  is("m1", "0+2@2 2+4@0 6+4@0 10+4@0", "also when it goes freely");
  start();
  drag(grab("m1", Edge, false), 6 * ppb);
  check(same(R.clip("m1")->len, 10) && same(R.clip("m2")->start, 8), "a plain clip made longer still goes over the next one");

  // ---- CT1: cuts
  start();
  R.S->deleteClips({"m2"});
  pull("m1", 0, 18);
  was = song();
  auto halves = [&](const std::string& what) {  // cut at 6: 0+4 4+2 | 6+2@2 8+4 12+4 16+2
    const auto c = on(2);
    check(c.size() == 6, what + ": six pieces (" + std::to_string(c.size()) + ")");
    if (c.size() != 6) return;
    is(c[0]->id, "0+4@0 4+2@0", what + ": before the cut a repeated clip");
    is(c[2]->id, "6+2@2 8+4@0 12+4@0 16+2@0", what + ": after it another one, in step");
    check(c[0]->rg != c[2]->rg && c[0]->rgL == 4 && c[2]->rgL == 4 && !c[0]->link.empty() && c[0]->link == c[2]->link, what + ": two chains, still sharing their notes");
  };
  R.A->select({"m1"}, false);
  R.A->locate(6);
  R.A->splitAtPlayhead();
  halves("split at the playhead");
  {
    const auto c = on(2);
    check(R.A->sel.size() == 2 && R.A->sel.count(c[0]->id) && R.A->sel.count(c[1]->id), "the part before the cut stays selected");
    const std::string b = c[2]->id;
    drag(grab(b, Edge, false), 2 * ppb);
    is(b, "6+2@2 8+4@0 12+4@0 16+4@0", "the second one pulls out on its own, in step");
    is("m1", "0+4@0 4+2@0", "the first one stays");
    undo();
    R.S->setClipNotes("m1", {{0, 1, .8, 50}}, false, "Edit notes");
    check(R.S->clipNotes(on(2)[3]->id).size() == 1, "notes edited in one part change in both");
    undo();
  }
  undo();
  check(song() == was && R.A->sel.size() == 5, "one undo step, and the whole clip is selected again");
  R.A->locate(58);
  R.A->setTool(ui::ArrangeScreen::Tool::Scissors);
  {
    const SkRect r = rect("m1");
    R.clickAt(r.left() + 6 * ppb, r.bottom() - 10);
    halves("the scissors");
    undo();
    R.clickAt(r.left() + 8 * ppb, r.bottom() - 10);
    const auto c = on(2);
    is(c[0]->id, "0+4@0 4+4@0", "a cut on a seam: two repeats before it");
    is(c[2]->id, "8+4@0 12+4@0 16+2@0", "and the rest after it");
    check(c.size() == 5 && c[1]->rg != c[2]->rg, "nothing is cut in two");
    undo();
    R.clickAt(r.left() + 3 * ppb, r.bottom() - 10);
    const auto d = on(2);
    check(d[0]->rg.empty() && same(d[0]->len, 3), "one cut repeat alone is a plain clip");
    is(d[1]->id, "3+1@3 4+4@0 8+4@0 12+4@0 16+2@0", "the rest goes round in step");
    undo();
  }
  R.A->setTool(ui::ArrangeScreen::Tool::Pointer);
  {
    const SkRect r = rect("m1");
    const SkPoint p{r.left() + 6 * ppb, r.bottom() - 10};
    R.at(PointerEvent::Move, p.x(), p.y());
    R.at(PointerEvent::Down, p.x(), p.y(), 0, 1, kAlt);
    R.at(PointerEvent::Up, p.x(), p.y(), 0, 1, kAlt);
    halves("Alt-click");
    undo();
  }
  const song::RangeSel rng = [] { song::RangeSel r; r.a = 6; r.b = 9; r.tracks = {2}; return r; }();
  check(R.S->cutAcross({2}, 6), "cut across the track");
  halves("a cut across tracks");
  undo();
  R.S->splitRange(rng);
  is(on(2)[0]->id, "0+4@0 4+2@0", "split at a range's edges: before it");
  is(on(2)[2]->id, "6+2@2 8+1@0", "the range");
  is(on(2)[4]->id, "9+3@1 12+4@0 16+2@0", "after it");
  undo();
  R.S->clearRange(rng);
  is(on(2)[0]->id, "0+4@0 4+2@0", "a range taken out: before it");
  is(on(2)[2]->id, "9+3@1 12+4@0 16+2@0", "after it, where it was");
  undo();
  R.S->editTime(1, 6, 9);
  is(on(2)[0]->id, "0+4@0 4+2@0", "time cut out: before it");
  is(on(2)[2]->id, "6+3@1 9+4@0 13+2@0", "after it, closed up and still a clip of its own");
  undo();
  R.S->editTime(1, 4, 8);
  check(on(2).size() == 4 && same(on(2)[1]->start, 4), "a whole repeat cut out of the time");
  undo();
  R.S->cropClips(R.S->chainOf("m1"), 3, 13);
  is(on(2)[0]->id, "3+1@3 4+4@0 8+4@0 12+1@0", "cropped to a range it is still one repeated clip");
  undo();
  {  // a clip dropped into it
    R.S->pasteClips({R.val("m1")}, {0}, 30, 2);
    const std::string n = on(2).back()->id;
    R.S->moveClips({{n, 6, -1}}, false, true);
    R.S->dropClips({n}, 1);
    R.S->endGesture();
    is(on(2)[0]->id, "0+4@0 4+2@0", "a clip dropped into it (No overlap): before it");
    is(on(2)[3]->id, "10+2@2 12+4@0 16+2@0", "after it");
    check(R.clip(n) && same(R.clip(n)->start, 6) && same(R.clip(n)->len, 4), "and the clip itself");
  }
  // a cut keeps the envelopes: pulled out again, the repeat has all of them
  start();
  R.S->deleteClips({"m2"});
  {
    fm::Value pts;
    std::string e;
    fm::json::read(R"({"vol":[{"b":0,"v":0.2,"c":0},{"b":1,"v":0.9,"c":0},{"b":3,"v":0.4,"c":0}]})", pts, e);
    R.S->editClip("m1", "Envelope", [&](fm::Value& c) { c = fm::objWith(c, fm::key("env"), pts); return true; });
  }
  pull("m1", 0, 8);
  R.S->splitClips({"m1"}, 6);
  {
    const std::string b = on(2)[2]->id;
    check(on(2).size() == 3 && R.clip(b)->rg.empty(), "half a repeat after the cut: plain");
    is(on(2)[0]->id, "0+4@0 4+2@0", "a repeat and a half before it");
    song::Song::Repeats r;
    R.S->openRepeats(on(2)[1]->id, r);
    R.S->layRepeats(r, 0, 8, false);  // (the plain half is in the way)
    is(on(2)[0]->id, "0+4@0 4+2@0", "it stops at its other half");
    R.S->deleteClips({b});
    R.S->openRepeats(on(2)[1]->id, r);
    R.S->layRepeats(r, 0, 8, false);
    const auto& env = on(2)[1]->env.at("vol");
    check(std::any_of(env.begin(), env.end(), [&](const auto& p) { return same(p.b, 3) && same(p.v, .4); }), "pulled out again it has its whole envelope");
  }
  // audio in a song with tempo changes stays in step
  start();
  R.S->deleteClips({"c4"});
  R.S->setTempoMap({{0, 120, false}, {5, 90, false}}, false);
  R.A->edited(true);
  pull("c2", 0, 24);
  R.S->splitClips(R.S->chainOf("c2"), 14);
  {
    const auto c = on(1);
    check(c.size() == 4 && R.S->chainOf(c[0]->id).size() == 2 && R.S->chainOf(c[2]->id).size() == 2, "a recording that runs freely: two repeated clips");
    const double off = c.size() == 4 ? c[2]->off : 0;
    song::Song::Repeats r;
    check(c.size() == 4 && R.S->openRepeats(c[2]->id, r) && std::fabs(r.unit() - 8) < 1e-3, "the second knows where its whole repeat begins");
    if (c.size() == 4) {
      const std::string id = c[2]->id;
      R.S->layRepeats(r, 14, 30, false);
      check(std::fabs(R.clip(id)->off - off) < 1e-3 && R.S->chainOf(id).size() == 3 && same(R.clip(R.S->chainOf(id)[1])->start, 16), "and pulled out it goes on in step");
    }
  }

  // ---- DC1: a double-click on an end
  start();
  R.S->deleteClips({"m2"});
  pull("m1", 0, 11);
  was = song();
  for (const Part part : {Edge, Corner}) {
    twice(grab("m1", part, false));
    is("m1", "0+4@0 4+4@0 8+4@0", "a double-click closes the end with the nearest whole repeat");
    check(R.A->sel.size() == 3, "all of it is selected");
    undo();
    check(song() == was, "in one undo step");
  }
  pull("m1", 0, 9);
  twice(grab("m1", Edge, false));
  is("m1", "0+4@0 4+4@0", "nearer to the one before: that one");
  was = song();
  twice(grab("m1", Edge, false));
  check(song() == was, "an end that is whole stays");
  R.S->moveClips({{R.S->chainOf("m1")[0], 8, -1}, {R.S->chainOf("m1")[1], 12, -1}}, false, false);
  pull("m1", 5, 16);
  twice(grab("m1", Edge, true));
  is("m1", "4+4@0 8+4@0 12+4@0", "the left end too");
  start();
  pull("m1", 0, 7);
  R.S->moveClips({{"m2", 7, -1}}, false, false);
  R.A->edited(true);
  twice(grab("m1", Edge, false));
  is("m1", "0+4@0", "with a clip in the way it closes with the last whole one that fits");
  start();
  was = song();
  twice(grab("m1", Edge, false));
  check(song() == was && R.A->pianoRoll() && R.A->pianoRoll()->isOpen(), "on a plain clip a double-click opens the notes, as before");
  R.A->pianoRoll()->close();
  R.settle();
  // fades keep their double-click
  start();
  R.S->deleteClips({"c4"});
  pull("c2", 0, 14);
  R.S->setFades("c2", 2, 0, false);
  R.A->edited(true);
  R.settle(.1);
  {
    const SkRect r = rect("c2");
    SkPoint dot{0, 0};
    for (float y = r.top() + 2; y < r.bottom() && !dot.y(); y += 2)
      for (float x = r.left() + 2; x < r.right() - 20 && !dot.y(); x += 2)
        if (zone({x, y}).zone == Z::FadeIn) dot = {x + 2, y + 2};
    check(zone(dot).zone == Z::FadeIn, "the fade's dot");
    twice(dot);
    check(same(R.clip("c2")->fi, 0) && R.S->chainOf("c2").size() == 2, "a double-click on it still takes the fade away");
  }
}
