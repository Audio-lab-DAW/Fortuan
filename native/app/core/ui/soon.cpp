// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the look of what is planned but not built yet (soon.h).
#include "core/ui/soon.h"

#include "core/safe_text.h"
#include "core/ui/widgets.h"
#include "include/effects/SkDashPathEffect.h"

namespace fn::ui {

void drawSoonLine(SkCanvas* c, const Theme& t, const SkRect& r, float radius) {
  SkPaint p;
  p.setAntiAlias(true);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(1);
  p.setColor(withAlpha(t.mut, 0.75f));
  const SkScalar dash[] = {4, 3};
  p.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(dash, 2), 0));
  c->drawRRect(SkRRect::MakeRectXY(r.makeInset(0.5f, 0.5f), radius, radius), p);
}

float drawSoonWord(SkCanvas* c, const Ctx& x, float right, float cy) {
  const SkFont f = x.text.inter(500, x.th.fs1);
  const float w = utf8::width(f, kSoon);
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(x.th.mut);
  utf8::draw(c, kSoon, right - w, cy + x.th.fs1 * 0.36f, f, p);
  return w + 8;
}

SoonRow::SoonRow(const std::string& name, const std::string& what) : fName(name) {
  row().alignItems(1).gap(10).padding(4, 8).shrink(0);
  View* t = add<View>();
  t->grow().shrink(1).gap(1);
  t->add<Label>(name, 2, Label::Mut, 600)->oneLine();
  t->add<Label>(what, 1, Label::Mut)->oneLine();
  add<Label>(kSoon, 1, Label::Mut, 500)->oneLine().shrink(0);
}

void SoonRow::paint(SkCanvas* c, const Ctx& x) { drawSoonLine(c, x.th, bounds(), ctlCorner(5)); }

}  // namespace fn::ui
