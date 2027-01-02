// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The line and the words of a tool in the hand (arrange/tool_aim.h).
#include "arrange/tool_aim.h"

#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/playhead.h"
#include "arrange/range_box.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "mixer/mixer_look.h"
#include "pianoroll/piano_roll.h"

namespace fn::ui {
namespace {
constexpr float kMostW = 150, kH = 20;
SkRect wordsRoom(const ToolAim& a, const SkRect& room) {  // beside the pointer, never under it, always in the picture
  const float k = std::max(1.f, pointerLook().toolSize);
  float x = a.at.x() + 24 * k, y = a.at.y() + 16 * k;
  if (x + kMostW > room.right()) x = a.at.x() - 14 * k - kMostW;
  y = std::min(y, room.bottom() - kH - 4);
  return SkRect::MakeXYWH(std::floor(x), std::floor(y), kMostW, kH);
}
}  // namespace

SkRect toolAimArea(const ToolAim& a, const SkRect& room) {
  SkRect r = SkRect::MakeEmpty();
  if (a.x >= 0) r.join(SkRect::MakeXYWH(a.x - 1, room.top(), 3, room.height()));
  if (a.y >= 0) r.join(SkRect::MakeXYWH(room.left(), a.y - 1, room.width(), 3));
  if (!a.say.empty()) r.join(wordsRoom(a, room));
  return r;
}

void drawToolAim(SkCanvas* c, const Ctx& x, const View* v, const ToolAim& a, const SkRect& room) {
  // very faint, one pixel of the screen thin (Ilja, 28 Dec 2026)
  const SkColor faint = withAlpha(x.th.ink, 0.22f);
  if (a.x >= room.left()) c->drawRect(LinePos::line(v, a.x, 0, room.top(), room.bottom()), fillP(faint));
  if (a.y >= room.top()) c->drawRect(SkRect::MakeXYWH(room.left(), LinePos::snap(v, a.y), room.width(), 1 / v->pixelScale()), fillP(faint));
  if (a.say.empty()) return;
  SkRect r = wordsRoom(a, room);
  SkFont f = x.text.ui();
  f.setSize(x.th.fs1);
  const float w = std::min(kMostW, f.measureText(a.say.data(), a.say.size(), SkTextEncoding::kUTF8) + 14);
  if (r.left() < a.at.x()) r.fLeft = r.right() - w;  // left of the pointer: close to it
  r.fRight = r.left() + w;
  c->drawRRect(SkRRect::MakeRectXY(r, 3, 3), fillP(0xe60c0d0e));  // colour: dark on any clip, as the pointer's edge
  lookText(c, x, a.say, r.left() + 7, r.bottom() - 6, x.th.fs1, SK_ColorWHITE, w);
}

// "6.2 Cut"
static std::string wordsOf(const song::Song* S, double beat, const char* does) {
  const ToolAids& a = toolAids();
  if (!a.text) return {};
  std::string t;
  if (S) {
    const song::SigMap::Pos q = S->sigs.pos(std::max(0.0, beat));
    t = ph::barText(q.bar + 1, int(q.in / (q.sig ? 4.0 / q.sig->d : 1) + 1e-6) + 1);
  }
  return a.text == 2 && does ? t + (t.empty() ? "" : "  ") + does : t;
}

ToolAim ArrTimeline::toolAim(SkPoint p, uint32_t mods) const {
  using Tool = ArrangeScreen::Tool;
  const song::Song* S = fS->song();
  const Tool t = fS->toolShown();
  const bool range = fG == G::Range && t == Tool::Marquee;
  if (!S || S->liveOn || p.x() < xOf(0) || !(fG == G::None || range) || fRangeG || fS->box()->held()) return {};
  const char* does = nullptr;
  bool snaps = false;
  switch (t) {
    case Tool::Scissors: does = "Cut", snaps = true; break;
    case Tool::Pencil: does = "Draw", snaps = true; break;
    case Tool::Marquee: does = "Select", snaps = true; break;
    case Tool::Lasso: does = "Select"; break;
    case Tool::Eraser: does = "Delete"; break;
    case Tool::Mute: does = "Mute"; break;
    case Tool::Glue: does = "Join"; break;
    case Tool::Fade: does = "Fade"; break;
    case Tool::Listen: does = "Play here"; break;
    default: return {};
  }
  if (t == Tool::Mute) {
    const ArrHit h = hitAt(p);
    if (h.track >= 0 && h.clip >= 0 && h.zone != ArrHit::Lane && S->tracks[(size_t)h.track].clips[(size_t)h.clip].mute) does = "Unmute";
  }
  ToolAim a;
  const std::string row = t == Tool::Marquee ? rowKey(p.y(), true) : std::string();
  const double raw = beatAt(p.x()), b = std::max(0.0, t == Tool::Marquee ? edgeBeat(raw, mods & kAlt, row, row) : snaps ? fS->snapBeat(raw, mods & kAlt) : raw);
  if (toolAids().guide) a.x = xOf(b);
  if (toolAids().guide == 2) a.y = p.y();
  a.at = toolAids().text ? p : SkPoint{0, 0};
  a.say = wordsOf(S, b, does);
  return a;
}

ToolAim PrCanvas::toolAim(SkPoint p, uint32_t mods) const {
  using T = PianoRoll::Tool;
  const song::Song* S = fR->screen() ? fR->screen()->song() : nullptr;
  if (fG != G::None || p.x() < KEYW || p.y() < RUL || p.y() >= gridBottom() || boxShown()) return {};
  const char* does = nullptr;
  bool snaps = false;
  switch (fR->toolShown()) {
    case T::Draw: does = "Draw", snaps = true; break;
    case T::Paint: does = "Paint", snaps = true; break;
    case T::Slice: does = "Cut", snaps = true; break;
    case T::Erase: does = "Delete"; break;
    case T::Mute: does = "Mute"; break;
    case T::Listen: does = "Play here"; break;
    default: return {};
  }
  ToolAim a;
  const double b = snaps ? fR->snapB(beatAt(p.x()), mods & kAlt) : beatAt(p.x());
  if (toolAids().guide) a.x = xOf(b);
  if (toolAids().guide == 2) a.y = p.y();
  a.at = toolAids().text ? p : SkPoint{0, 0};
  a.say = wordsOf(S, b + fR->songOff(), does);
  return a;
}

void PrCanvas::aim(const ToolAim& a) {
  if (a == fAim) return;
  fAim = a;
  overlayMoved();
}

}  // namespace fn::ui
