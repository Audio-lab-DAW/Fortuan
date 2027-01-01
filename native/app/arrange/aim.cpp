// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the pointer means in the tracks where several things that can be grabbed lie on each other: the parts of
// a clip, the playhead, and a marquee with its handles and edges (docs/native-ui/arrangement.md, "Where two grab zones meet").
// The hover, the pointer's shape, the hint and the press all ask aimAt(), so what lights up is what a press takes.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/lane_hand.h"
#include "rest/clip_lanes.h"
#include "arrange/notes_mark.h"
#include "arrange/turn_mark.h"
#include "arrange/range_box.h"
#include "core/ui/grab.h"

namespace fn::ui {
namespace {
constexpr float kPlayReach = 7;    // the playhead's line, to either side
constexpr float kEdgeReach = 6;    // a marquee's edge, to either side
constexpr float kSameLine = 0.5f;  // a clip's edge and a marquee's this near are one line:
constexpr float kFrameKeeps = 3;   // the marquee has this much around it, what is further in belongs to the clip's edge
}  // namespace

bool ArrTimeline::parts(const ArrHit& h) const {
  if (h.clip < 0 || h.zone == ArrHit::None || h.zone == ArrHit::Body || h.zone == ArrHit::Lane || h.zone == ArrHit::BlendMid) return false;  // (a crossfade's middle is as wide as a clip)
  if (h.zone == ArrHit::Gain || h.zone == ArrHit::Slide) return false;  // so are the gain's line and the lower edge: the playhead and a marquee come first
  const ArrangeScreen::Tool t = fS->toolShown();
  return t == ArrangeScreen::Tool::Pointer || (t == ArrangeScreen::Tool::Warp && h.zone == ArrHit::WarpMarker);
}

// a lane of the open editor in an audio clip, or a value on it, has the press there
bool ArrTimeline::laneHas(const ArrHit& h, SkPoint p, Cursor* shape) const {
  Cursor own = Cursor::None;
  if (h.clip < 0 || h.zone != ArrHit::Body || fS->toolShown() != ArrangeScreen::Tool::Pointer || !fS->lanesOn(h.clipId) || !fS->clipLanes->cursor(p, clipRect(h.track, h.clip), own)) return false;
  if (shape) *shape = own;
  return true;
}

bool ArrTimeline::drawnPart(const ArrHit& h, SkPoint p) const {
  switch (h.zone) {
    case ArrHit::Repeat: case ArrHit::RepeatL: { ArrHit corner; return tabAt(h.track, p, &corner); }  // elsewhere it is the edge beside the name
    case ArrHit::FadeIn: case ArrHit::FadeOut: case ArrHit::FadeInCurve: case ArrHit::FadeOutCurve:
    case ArrHit::WarpMarker: case ArrHit::Blend: case ArrHit::BlendCurve: return true;
    default: return false;
  }
}

float ArrTimeline::lineOff(const ArrHit& h, SkPoint p) const {
  const SkRect r = clipRect(h.track, h.clip);
  return std::min(std::fabs(p.x() - r.left()), std::fabs(p.x() - r.right()));
}

// on a marquee's edge: a corner, a square or a dot of a clip wins where it is drawn, else the nearer line. Where both are one line the
// marquee has the points around it, the clip what is further inside
bool ArrTimeline::clipFirst(SkPoint p, const ArrHit& h, const Aim& a, const ArrangeScreen::Range& q) const {
  if (!parts(h) || h.zone == ArrHit::Seam) return false;  // (the first seam of a repeated clip gives way to a marquee)
  if (drawnPart(h, p)) return true;
  if (!(a.zone & 6)) return true;  // its upper or lower edge goes across the clip's: the clip's is the shorter one
  if (a.zone & 24) return false;   // the marquee's corner
  const SkRect r = fS->rangeRect(q);
  const float frame = std::fabs(p.x() - (a.zone & 2 ? r.left() : r.right())), nearer = frame - lineOff(h, p);
  const float by = std::fabs(nearer) <= kSameLine ? frame - kFrameKeeps : nearer;
  return by > (fAim.what == Aim::Clip && parts(fAim.hit) ? -kGrabHold : fAim.what == Aim::Edge ? kGrabHold : 0);
}

ArrTimeline::Aim ArrTimeline::aimAt(SkPoint p) const {
  using T = ArrangeScreen::Tool;
  Aim a;
  if (!fS->fSong) return a;
  a.hit = hitAt(p);
  a.what = Aim::Clip;
  const T tool = fS->toolShown();
  const bool own = fOwnHand || (fS->ownHand() && tool != T::Pointer);  // a tool by its own key or button: a marquee is not meant
  auto is = [&](Aim::What w) {
    a.what = w;
    if (a.hit.zone != ArrHit::Lane) a.hit.zone = a.hit.clip >= 0 ? ArrHit::Body : ArrHit::None;  // nothing of the clip is lit then
    a.hit.marker = -1;
    a.hit.blend[0].clear();
    a.hit.blend[1].clear();
    return a;
  };
  // the playhead, where the tool has nothing else to do with a press
  float play = std::fabs(p.x() - xOf(fS->fBeat));
  if (play >= kPlayReach + (fAim.what == Aim::Playhead ? kGrabHold : 0) || laneHas(a.hit, p) || a.hit.zone == ArrHit::Lane || (tool == T::Pointer && a.hit.zone == ArrHit::Body && !fHand->foldedAt(p, a.hit).empty()) || tool == T::Marquee || tool == T::Lasso || (fS->moreLit() >= 0 && tool != T::Pointer)) play = 1e9f;

  if (!own && (fS->range.on() || !fS->more.empty())) {
    const ArrangeScreen::Range* q = &fS->range;
    if (fS->range.on()) {
      a.part = fS->box()->part(p);
      if (a.part == RangeBox::FrameL || a.part == RangeBox::FrameR) { a.zone = a.part == RangeBox::FrameL ? 2 : 4; a.part = 0; return is(Aim::Edge); }  // an end of the blue band
      if (a.part) { a.zone = rangeZone(p); return is(Aim::Handle); }
      a.zone = rangeZone(p);
    }
    for (size_t i = fS->more.size(); !a.zone && i-- > 0;)
      if (const int z = rangeZone(p, fS->more[i])) { a.zone = z; a.other = (int)i; q = &fS->more[i]; }
    if (a.zone > 1) {
      if (clipFirst(p, a.hit, a, *q)) return a;
      const SkRect r = fS->rangeRect(*q);
      const float side = a.zone & 6 ? std::fabs(p.x() - (a.zone & 2 ? r.left() : r.right())) : 0;
      if (a.zone & 6 ? firstTakes(side, play, fAim.what == Aim::Edge ? 1 : fAim.what == Aim::Playhead ? 2 : 0) : play >= kPlayReach) return is(Aim::Edge);
      return is(Aim::Playhead);
    }
    if (a.zone == 1 && !fS->rangeNarrow()) {
      if (parts(a.hit) && a.hit.zone != ArrHit::Seam) return a;  // a clip's own edges and handles, but not a repeated clip's seam
      return is(play < 1e8f ? Aim::Playhead : Aim::Inside);
    }
    if (a.zone == 1) return is(Aim::Inside);  // the cutting line
  }

  if (play > 1e8f) return a;
  // the playhead against the clip under it: the small parts have their own places, the playhead all the rest. What is lit stays
  // lit until the pointer is a little past the border
  const SkPoint round[4] = {{p.x() - kGrabHold, p.y()}, {p.x() + kGrabHold, p.y()}, {p.x(), p.y() - kGrabHold}, {p.x(), p.y() + kGrabHold}};
  if (parts(a.hit)) {
    if (fAim.what != Aim::Playhead) return a;
    if (std::all_of(round, round + 4, [&](SkPoint q) { return parts(hitAt(q)); })) return a;
    return is(Aim::Playhead);
  }
  if (a.hit.clip >= 0 && fS->toolShown() == T::Pointer && NoteMarks::has(fS->fSong->tracks[(size_t)a.hit.track].clips[(size_t)a.hit.clip]) &&
      NoteMarks::clipMark(wholeRect(a.hit.track, a.hit.clip)).contains(p.x(), p.y())) return a;  // your note's corner
  if (a.hit.clip >= 0 && fS->toolShown() == T::Pointer && TurnMark::of(fS->fSong->tracks[(size_t)a.hit.track].clips[(size_t)a.hit.clip], wholeRect(a.hit.track, a.hit.clip)).contains(p.x(), p.y())) return a;  // the two arrows that turn it around
  if (fAim.what == Aim::Clip && parts(fAim.hit))
    for (SkPoint q : round)
      if (ArrHit h = hitAt(q); h.zone == fAim.hit.zone && h.clipId == fAim.hit.clipId && h.marker == fAim.hit.marker) { a.hit = h; return a; }
  return is(Aim::Playhead);
}

int ArrTimeline::rangeZone(SkPoint p, const ArrangeScreen::Range& q) const {
  const SkRect r = fS->rangeRect(q);
  if (r.isEmpty()) return 0;
  if (fS->rangeNarrow()) return p.y() >= r.top() && p.y() < r.bottom() && std::fabs(p.x() - r.left()) <= 6 ? 1 : 0;
  if (!r.makeOutset(kEdgeReach, kEdgeReach).contains(p.x(), p.y())) return 0;
  const float ex = std::min(kEdgeReach, r.width() / 4), ey = std::min(kEdgeReach, r.height() / 4);
  int z = 0;
  if (std::fabs(p.x() - r.left()) <= ex || p.x() < r.left()) z |= 2;
  else if (std::fabs(p.x() - r.right()) <= ex || p.x() > r.right()) z |= 4;
  if (std::fabs(p.y() - r.top()) <= ey || p.y() < r.top()) z |= 8;
  else if (std::fabs(p.y() - r.bottom()) <= ey || p.y() > r.bottom()) z |= 16;
  return z ? z : 1;
}

}  // namespace fn::ui
