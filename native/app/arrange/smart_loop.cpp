// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Smart loop in the arrangement (Ilja, 30 Dec 2026): L and the loop button take the bars at the playhead that go round best
// (song/smart_loop.h says which). The button's menu, the loop it shows in the ruler before it is taken, and the marks at
// the lengths that go round while an end is dragged. docs/native-ui/smart-loop.md
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/frame_bars.h"
#include "arrange/loop_hand.h"
#include "core/safe_text.h"
#include "core/ui/theme.h"
#include "song/smart_loop.h"

namespace fn::ui {

namespace {
constexpr double kSame = 1e-6;
constexpr float kHint = 0.5f;       // of the loop's colour: a loop that is only shown
constexpr double kClean = 0.85, kSoft = 0.6;  // from here an end is not heard; from there softly
}  // namespace

bool ArrangeScreen::smartLoopOn() const { return !pref || pref("arrange.loopAt") != "last"; }
bool ArrangeScreen::smartWaits() const { return !pref || pref("arrange.loopStart") != "now"; }
int ArrangeScreen::smartBars() const { return pref ? std::clamp(std::atoi(pref("arrange.loopLength").c_str()), 0, 64) : 0; }

std::vector<song::SmartLoop> ArrangeScreen::smartFind(int bars) const {
  if (!fSong) return {};
  song::SmartLoopAsk q;
  q.beat = fBeat;
  q.bars = bars;
  q.wait = smartWaits();
  q.playing = playing();
  return song::smartLoops(*fSong, q);
}

bool ArrangeScreen::isSmart() const { return fSong && fSmart.b > fSmart.a && std::fabs(fSong->loopA - fSmart.a) < kSame && std::fabs(fSong->loopB - fSmart.b) < kSame; }

void ArrangeScreen::smartTake(int n) {
  if (!fSong) return;
  if (n == 0 || fSmart.found.empty()) {
    fSmart.found = smartFind(smartBars());
    fSmart.at = 0;
  } else {
    fSmart.at = (fSmart.at + n) % (int)fSmart.found.size();
  }
  if (fSmart.found.empty()) return;
  const song::SmartLoop L = fSmart.found[(size_t)fSmart.at];
  if (!isSmart() && fSong->loopB > fSong->loopA && !(fSong->loopA == 0 && fSong->loopB == 16)) { fSmart.drawnA = fSong->loopA; fSmart.drawnB = fSong->loopB; }
  fSmart.a = L.a; fSmart.b = L.b;
  smartHint(-1);
  loopTo(true, L.a, L.b);
  if (!fSmart.pitches) { fSmart.pitches = true; measureTones(); }  // with the notes heard in recordings the next one is better still
}

// L and the loop button. Off: off. On: the loop drawn by hand while the playhead is in it, else the best bars at the playhead
void ArrangeScreen::loopKey() {
  if (!fSong || fSong->liveOn || clipLoop() || fSong->loopOn || !smartLoopOn()) { smartHint(-1); return toggleLoop(); }
  const bool first = fSong->loopA == 0 && fSong->loopB == 16;  // every new song has it, nobody drew it
  if (!isSmart() && !first && fSong->loopB > fSong->loopA && fBeat >= fSong->loopA - kSame && fBeat < fSong->loopB - kSame) { smartHint(-1); return toggleLoop(); }
  smartTake(0);
}

// Ilja, 30 Dec 2026: "if I'm in a loop and I click somewhere outside the loop, it should not loop again when it passes the loop".
// A loop drawn by hand stays on, as before
void ArrangeScreen::smartLeave(double beat) {
  if (!fSong || !fSong->loopOn || fSong->liveOn || clipLoop() || !isSmart() || (beat >= fSong->loopA - kSame && beat < fSong->loopB - kSame)) return;
  loopTo(false, fSong->loopA, fSong->loopB);
}

void ArrangeScreen::smartNext() {
  if (!fSong || fSong->liveOn || clipLoop()) return;
  // still the one it found, and the playhead still in it: the next of the same list
  const bool same = fSong->loopOn && isSmart() && fSmart.found.size() > 1 && fBeat < fSmart.b;  // it may still be on its way to the loop
  if (!same) return smartTake(0);
  for (size_t k = 0; k < fSmart.found.size(); ++k) {  // one the playhead is not behind already
    const song::SmartLoop& L = fSmart.found[(size_t)(fSmart.at + 1) % fSmart.found.size()];
    if (L.b > fBeat + (playing() ? 1 : kSame)) break;
    fSmart.at = (fSmart.at + 1) % (int)fSmart.found.size();
  }
  smartTake(1);
}

// shows in the ruler what L would loop: the pointer rests on the button or on a length in its menu. bars < 0: nothing
void ArrangeScreen::smartHint(int bars) {
  double a = 0, b = 0;
  if (bars >= 0 && fSong && !fSong->liveOn && !clipLoop())
    if (const auto L = smartFind(bars); !L.empty()) { a = L[0].a; b = L[0].b; }
  if (a == fSmart.hintA && b == fSmart.hintB) return;
  fSmart.hintA = a; fSmart.hintB = b;
  if (fRuler) fRuler->overlayMoved();
}

void ArrangeScreen::loopMenu(View* at) {
  std::vector<MenuItem> v;
  auto item = [&](std::string label, std::function<void()> run) -> MenuItem& { MenuItem m; m.label = std::move(label); m.run = std::move(run); v.push_back(std::move(m)); return v.back(); };
  auto head = [&](const char* t) { item(t, {}).head = true; };
  auto line = [&] { item("-", {}); };
  const bool smart = smartLoopOn(), free = fSong && !fSong->liveOn && !clipLoop();
  auto set = [this](const char* id, const char* val) { if (setPref) setPref(id, val); };
  // a new choice counts at once for a smart loop that is running
  auto again = [this] { if (fSong && fSong->loopOn && isSmart() && !clipLoop()) smartTake(0); };
  head("Smart loop");
  MenuItem& on = item("Loop at playhead", [set, smart] { set("arrange.loopAt", smart ? "last" : ""); });
  on.check = on.onOff = true; on.checked = smart; on.shortcut = "=transport.loop";
  on.tip = "On: takes the best bars at the playhead. Off: the last loop comes back";
  MenuItem& w = item("Wait for right moment", [this, set, again] { set("arrange.loopStart", smartWaits() ? "now" : ""); again(); });
  w.check = w.onOff = true; w.checked = smartWaits(); w.disabled = !smart;
  w.tip = "On: plays on and goes round on a bar line. Off: loops at once, the bars you just heard";
  head("Length");
  auto choice = [&](std::string name, int n) {
    MenuItem& m = item(std::move(name), [set, again, n] { set("arrange.loopLength", n ? std::to_string(n).c_str() : ""); again(); });
    m.check = true; m.checked = smartBars() == n; m.disabled = !smart;
    if (smart && free) m.hover = [this, n](bool in) { smartHint(in ? n : -1); };
  };
  choice("Best fit", 0);
  choice("1 Bar", 1);
  choice("2 bars", 2);
  choice("4 bars", 4);
  choice("8 bars", 8);
  choice("16 bars", 16);
  line();
  auto act = [&](const char* name, const char* id) { addCmd(v, name, id, (std::string("=") + id).c_str()); };
  act("Next best loop", "loop.smartNext");
  act("Half as long", "loop.half");
  act("Twice as long", "loop.double");
  if (free && fSmart.drawnB > fSmart.drawnA && isSmart()) item("Back to drawn loop", [this] { loopTo(true, fSmart.drawnA, fSmart.drawnB); });
  act("Keep loop…", "loop.keep");
  addControlItems(v, "transport.loop");
  openBarMenu(at, std::move(v));
}

// ---- the ruler

// an outline where the loop would be
void drawSmartHint(SkCanvas* c, const View* v, float x1, float x2, float bottom) {
  const float w = std::max(1.f, std::round(v->pixelScale())) / v->pixelScale();
  x1 = LinePos::snap(v, x1); x2 = std::max(x1 + 2 * w, LinePos::snap(v, x2));
  c->drawRect(SkRect::MakeLTRB(x1, 0, x2, bottom), fillP(withAlpha(loopCol(), 0.12f)));
  SkPaint p = fillP(withAlpha(loopCol(), kHint));
  p.setAntiAlias(false);
  c->drawRect(SkRect::MakeLTRB(x1, 0, x1 + 2 * w, bottom), p);
  c->drawRect(SkRect::MakeLTRB(x2 - 2 * w, 0, x2, bottom), p);
  c->drawRect(SkRect::MakeLTRB(x1, 0, x2, w), p);
}

// Where the end in the hand makes a loop: 1, 2, 4, 8, 16 or 32 bars from the other end, and how well each goes round. Only real
// lengths, each with its number (Ilja, 30 Dec 2026, of many equal marks: "it's not clear how far you should go").
// `still` = the other end, right = the end behind it is dragged
void ArrangeScreen::smartMarks(double still, bool right) {
  auto& M = fSmart.marks;
  if (!fSong || clipLoop() || !smartLoopOn()) return smartMarksOff();
  if (fSmart.still == still && fSmart.right == right) return;
  fSmart.still = still; fSmart.right = right;
  M.clear();
  const song::SigMap& G = fSong->sigs;
  const song::SigMap::Pos p = G.pos(std::max(0.0, still));
  double end = 0;
  for (const song::Track& t : fSong->tracks) for (const song::Clip& k : t.clips) end = std::max(end, k.start + k.len);
  const song::SeamEar ear(*fSong, G.barStart(std::max(0, p.bar - (right ? 1 : 33))), G.barStart(p.bar + (right ? 35 : 3)));
  double most = -1;
  int best = -1;
  for (int n : {1, 2, 4, 8, 16, 32}) {
    if (!right && p.bar < n) break;
    const double x = G.barStart(right ? p.bar + n : p.bar - n) + p.in, a = right ? still : x, b = right ? x : still;
    if (b > end + kSame) break;
    const double good = ear.alike(a, b) - 0.3 * ear.cut(a, b), score = good - song::SeamEar::lengthCost(n);
    if (score > most) { most = score; best = (int)M.size(); }
    M.push_back({x, n, good, false});
  }
  if (best >= 0) M[(size_t)best].best = true;
}
void ArrangeScreen::smartMarksOff() { fSmart.marks.clear(); fSmart.still = -1; }

// an end in the hand goes onto a mark it is close to
double ArrangeScreen::smartPull(double beat, double free) const {
  double to = free, reach = 9 / fV.ppb;
  for (const SmartMark& m : fSmart.marks) if (std::fabs(m.at - beat) < reach) { reach = std::fabs(m.at - beat); to = m.at; }
  return to;
}

void ArrRuler::drawSmart(SkCanvas* c, const Ctx& x) {
  const ArrangeScreen::SmartNow& N = fS->fSmart;
  auto X = [&](double b) { return float((b - fS->fV.x0) * fS->fV.ppb); };
  if (N.hintB > N.hintA) drawSmartHint(c, this, X(N.hintA), X(N.hintB), kRowA - 1);
  if (N.marks.empty() || (fHand.d != LoopHand::D::EdgeA && fHand.d != LoopHand::D::EdgeB && fHand.d != LoopHand::D::NewLoop)) return;
  const SkColor green = pageC(0xff3ecf8e), yellow = pageC(0xffecc95c), grey = x.th.flat ? x.th.lab : pageC(0xff9a9ea8), dark = 0xff06140d;  // colour: dark on green in every theme, as on Play
  const SkFont f = x.text.inter(700, 10);
  std::vector<SkRect> taken;
  for (int round = 0; round < 2; ++round)  // the best first: where two would lie over each other the other one gives way
    for (const auto& m : N.marks) {
      if (m.best != (round == 0)) continue;
      const float at = LinePos::snap(this, X(m.at));
      if (at < area().left() - 20 || at > area().right() + 20) continue;
      const float star = m.best ? 11 : 0;
      std::string t = std::to_string(m.bars) + (m.bars == 1 ? " bar" : " bars");
      SkRect r;
      bool room = false;
      for (int shorter = 0; shorter < 2 && !room; ++shorter) {  // the number alone where the words do not fit
        if (shorter) t = std::to_string(m.bars);
        const float w = utf8::width(f, t) + 9 + star;
        r = SkRect::MakeXYWH(std::round(at - w / 2), kRowA + 1, w, 13);  // in the row of the times: a number over the bar numbers reads as a bar
        room = std::none_of(taken.begin(), taken.end(), [&](const SkRect& q) { return q.left() < r.right() + 2 && q.right() > r.left() - 2; });
      }
      if (!room) continue;
      taken.push_back(r);
      const bool clean = m.seam >= kClean, soft = !clean && m.seam >= kSoft;
      const SkColor col = clean ? green : soft ? yellow : grey;
      const SkRRect pill = SkRRect::MakeRectXY(r, ctlCorner(4), ctlCorner(4));
      SkPaint face = fillP(clean ? col : lowGround(x.th));
      face.setAntiAlias(true);
      c->drawRRect(pill, face);
      if (soft) { SkPaint line = lineP(col); line.setAntiAlias(true); c->drawRRect(SkRRect::MakeRectXY(r.makeInset(.5f, .5f), ctlCorner(4), ctlCorner(4)), line); }
      const SkColor ink = clean ? dark : col;
      if (m.best) {
        SkPoint s[10];
        for (int i = 0; i < 10; ++i) {
          const float q = i % 2 ? 1.9f : 4.4f, u = float(i * 3.14159265 / 5);
          s[i] = {r.left() + 9 + q * std::sin(u), r.centerY() + .3f - q * std::cos(u)};
        }
        SkPaint sp = fillP(ink);
        sp.setAntiAlias(true);
        c->drawPath(SkPath::Polygon({s, 10}, true), sp);
      }
      utf8::draw(c, t, r.left() + 4.5f + star, r.centerY() + 3.6f, f, fillP(ink));
      c->drawRect(SkRect::MakeLTRB(at - .5f, 0, at + .5f, r.top()), fillP(withAlpha(col, .8f)));
    }
}

}  // namespace fn::ui
