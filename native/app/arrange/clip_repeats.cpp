// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a repeated clip in the hand (Ilja's picks of 27 Dec 2026, EN1 SM1 EM2 CN2 SN1 NB1 CT1 DC1). Its ends move where
// the pointer goes, at the corner and at the edge below it; every repeat keeps its length. They stop on the grid, at whole repeats
// and at the clip beside them. Its first seam makes every repeat longer or shorter, while the clip stays where it is. A double-click
// on an end closes it with a whole repeat. Also what the clip shows of it: the part of a repeat that has no notes.
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"

namespace fn::ui {

namespace {
constexpr double kNearWhole = 12, kNearNotes = 10;  // points from which a whole repeat, and the end of the notes, catch
constexpr float kHatch = 7;                         // points between two lines of the hatch
}  // namespace

bool ArrTimeline::endCut(const song::Clip& k, bool right) {
  return k.chain >= 0 && k.repN > 1 && (right ? k.repI + 1 == k.repN : k.repI == 0) && k.len < k.rgL - 1e-3;
}

double ArrTimeline::pulledTo(const song::Song::Repeats& r, double d, bool left, bool loose) const {
  const double hand = (left ? r.a : r.b) + d, whole = loose ? NAN : r.wholeEnd(hand, left);
  double to = fS->snapBeat(hand, loose);
  if (std::fabs(whole - hand) * fS->fV.ppb < kNearWhole && std::fabs(whole - to) > 1e-9) to = fS->snapBeat(whole, true);  // (no line to a place it does not hold to)
  return left ? std::clamp(to, std::min(r.a, r.lo), r.b - .25) : std::min(std::max(to, r.a + .25), std::max(r.b, r.hi));
}

double ArrTimeline::nearNotes(double hand, double len, double off, const std::string& id, bool loose) const {
  int t, i;
  if (loose || !fS->fSong->findClip(id, t, i)) return len;
  const auto [a, b] = fS->fSong->notesSpan(fS->fSong->tracks[(size_t)t].clips[(size_t)i]);
  const double room = b - off;
  return b > a && room > 1 / 16.0 && std::fabs(hand - room) * fS->fV.ppb < kNearNotes ? room : len;
}

void ArrTimeline::pullSel(const song::Song::Repeats& r) {
  const size_t n = std::min(r.ids.size(), (size_t)std::max(0, r.n));
  if (std::none_of(r.ids.begin(), r.ids.begin() + (long)n, [&](const std::string& id) { return fS->sel.count(id) > 0; })) return;
  fS->sel.insert(r.ids.begin(), r.ids.begin() + (long)n);
}

void ArrTimeline::groupPulled(double by, bool left) {
  fS->fSong->groupEdges(fGroup, by, left, true);
  for (const song::Song::Group::Chain& q : fGroup.chains) pullSel(q.now);
}

void ArrTimeline::pullEnd(double d, bool left, bool loose) {
  song::Song* S = fS->fSong.get();
  double to = pulledTo(fRep, d, left, loose);
  if (!fRepMates.empty()) {  // edited together: all stop where the first of them has to
    double by = to - (left ? fRep.a : fRep.b);
    auto stop = [&](const song::Song::Repeats& m) { by = left ? std::max(by, std::min(0.0, m.lo - m.a)) : std::min(by, std::max(0.0, m.hi - m.b)); };
    stop(fRep);
    for (const song::Song::Repeats& m : fRepMates) stop(m);
    to = (left ? fRep.a : fRep.b) + by;
  }
  if (fGroupOn) groupPulled(to - (left ? fRep.a : fRep.b), left);
  else {
    S->layRepeats(fRep, left ? to : fRep.a, left ? fRep.b : to, true);
    pullSel(fRep);
    const double by = to - (left ? fRep.a : fRep.b);
    for (song::Song::Repeats& m : fRepMates) { S->layRepeats(m, left ? m.a + by : m.a, left ? m.b : m.b + by, true); pullSel(m); }
  }
  fS->liveEdited();
}

void ArrTimeline::mateRepeats(int edge) {
  fRepMates.clear();
  if (fRep.ids.empty()) return;
  for (const std::string& id : fS->fSong->editMates(fClipId, edge))
    if (song::Song::Repeats r; std::find(fRep.ids.begin(), fRep.ids.end(), id) == fRep.ids.end() && fS->fSong->openRepeats(id, r)) fRepMates.push_back(std::move(r));
  fRepMates0 = fRepMates;
}

void ArrTimeline::pullSeam(double d, bool loose) {
  const double step = loose ? 0 : fS->snapStep(), least = std::max(step, 1 / 16.0), hand = fRep0.l + d;
  const double line = step > 0 ? std::round(hand / step) * step : hand, len = nearNotes(hand, line, fRep0.o, fRep.ids.front(), loose);
  // at least one step of the first repeat stays in sight, also when it is cut (the end of the notes may lie before a wide step)
  const double l = std::max(len, fRep0.a - fRep0.unit() + (len == line ? least : 1 / 16.0));
  fS->fSong->seamRepeats(fRep0, fRep, l, true);
  pullSel(fRep);
  for (size_t i = 0; i < fRepMates.size(); ++i) if (fRepMates[i].n > 1 && std::fabs(fRepMates0[i].l - fRep0.l) < 1e-3) { fS->fSong->seamRepeats(fRepMates0[i], fRepMates[i], l, true); pullSel(fRepMates[i]); }
  fS->liveEdited();
}

bool ArrTimeline::closeEnd(const ArrHit& h) {
  song::Song* S = fS->fSong.get();
  if (S->tracks[(size_t)h.track].clips[(size_t)h.clip].chain < 0 || fS->toolNow() != ArrangeScreen::Tool::Pointer) return false;
  const bool left = h.zone == ArrHit::RepeatL || h.zone == ArrHit::ResizeL;
  song::Song::Repeats r;
  if (!S->openRepeats(h.clipId, r)) return true;  // locked: the user has heard why
  const double now = left ? r.a : r.b, to = r.wholeEnd(now, left);
  if (std::isnan(to) || std::fabs(to - now) < 1e-6) return true;
  std::vector<song::Song::Repeats> all{r};
  for (const std::string& id : S->editMates(h.clipId, left ? 0 : 1))
    if (song::Song::Repeats m; id != h.clipId && S->openRepeats(id, m)) all.push_back(m);
  bool ok = false;
  for (song::Song::Repeats& m : all) ok = S->layRepeats(m, left ? m.a + to - now : m.a, left ? m.b : m.b + to - now, true, "Close with a whole repeat") || ok;
  S->endGesture();
  if (ok) {
    fS->select({r.ids.front()}, false);
    fS->edited();
  }
  return true;
}

// room without notes: a little darker, with a faint hatch, so silence reads as silence. Drawn with the clip, never by itself
void ArrTimeline::drawNoNotes(SkCanvas* c, const song::Clip& k, const SkRect& r) {
  if (!k.midi || fS->latencyActive()) return;
  const auto [a, b] = fS->fSong->notesSpan(k);
  if (b <= a) return;
  const double end = k.start + k.len, holes[2][2] = {{k.start, std::min(end, k.start + a - k.off)}, {std::max(k.start, k.start + b - k.off), end}};
  const float top = bodyTop(r), h = r.bottom() - top;
  for (const auto& q : holes) {
    if (q[1] - q[0] < 1e-3) continue;
    const float x0 = std::max(r.left(), xOf(q[0])), x1 = std::min(r.right(), xOf(q[1]));
    if (x1 - x0 < 0.5f) continue;
    c->drawRect(SkRect::MakeLTRB(x0, top, x1, r.bottom()), fillP(SkColorSetARGB(46, 0, 0, 0)));
    const float from = std::max(x0, 0.f), to = std::min(x1, bounds().width());  // only what is in sight
    if (h < 6 || to - from < 3) continue;
    c->save();
    c->clipRect(SkRect::MakeLTRB(x0, top, x1, r.bottom()));
    std::vector<SkPoint> p;
    for (float x = x0 + std::floor((from - h - x0) / kHatch) * kHatch; x < to; x += kHatch) { p.push_back({x, r.bottom()}); p.push_back({x + h, top}); }
    SkPaint line = lineP(SkColorSetARGB(34, 255, 255, 255));
    line.setAntiAlias(true);
    c->drawPoints(SkCanvas::kLines_PointMode, {p.data(), p.size()}, line);
    c->restore();
  }
}

// cut there. Of a repeated clip that was selected the part before the cut stays selected, as of any other clip
bool ArrangeScreen::splitAt(const std::vector<std::string>& ids, double at) {
  if (!fSong) return false;
  std::vector<std::string> after;
  for (const song::Track& t : fSong->tracks) {
    std::set<int> through;  // the repeated clips the cut goes through
    for (const song::Clip& c : t.clips) if (c.chain >= 0 && c.start < at - 0.0101 && sel.count(c.id)) through.insert(c.chain);
    for (const song::Clip& c : t.clips) if (c.chain >= 0 && c.start >= at - 0.0101 && through.count(c.chain)) after.push_back(c.id);
  }
  if (!fSong->splitClips(ids, at)) return false;
  for (const std::string& id : after) sel.erase(id);
  edited();
  return true;
}

}  // namespace fn::ui
