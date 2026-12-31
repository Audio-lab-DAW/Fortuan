// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the mark of a clip that turns around, see turn_mark.h.
#include "arrange/turn_mark.h"

#include "arrange/notes_mark.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "song/song.h"

namespace fn::ui {

SkRect TurnMark::of(const song::Clip& c, const SkRect& r) {
  constexpr float W = 16, H = 11;
  if (!c.turns || r.width() < 48 || r.height() < 16) return SkRect::MakeEmpty();
  const SkRect note = NoteMarks::has(c) ? NoteMarks::clipMark(r) : SkRect::MakeEmpty();
  const float end = note.isEmpty() ? r.right() - 19 : note.left() - 3;  // clear of the corner, as the note's mark
  return SkRect::MakeXYWH(end - W, r.top() + 2.5f, W, H);
}

void TurnMark::draw(SkCanvas* c, const SkRect& m, SkColor chip, SkColor ink) {
  if (m.isEmpty()) return;
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(chip);
  c->drawRRect(SkRRect::MakeRectXY(m, 3, 3), p);
  p.setColor(ink);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(1.2f);
  p.setStrokeCap(SkPaint::kRound_Cap);
  const float l = m.left() + 3.5f, r = m.right() - 3.5f, a = m.centerY() - 1.9f, b = m.centerY() + 1.9f, h = 2;
  SkPath s;  // one arrow to the right, one back under it
  s.moveTo(l, a);
  s.lineTo(r, a);
  s.lineTo(r - h, a - h);
  s.moveTo(r, b);
  s.lineTo(l, b);
  s.lineTo(l + h, b + h);
  c->drawPath(s, p);
}

}  // namespace fn::ui
