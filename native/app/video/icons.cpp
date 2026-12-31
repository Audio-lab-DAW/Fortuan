// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see icons.h.
#include "video/icons.h"

#include <map>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/utils/SkParsePath.h"
#include "yoga/Yoga.h"

namespace fn::video {
namespace {
const char* kStep[kSteps] = {
    "M5 5h14a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2z M7 5v14 M17 5v14 M3 9.5h4 M3 14.5h4 M17 9.5h4 M17 14.5h4",
    "M12 3l4 4-4 4-4-4z M12 11v9 M3 20h18 M6 17v3 M18 17v3",
    "M9 3h6l4 18H5z M12 16l5-10 M7 16h10",
    "M4 10v4 M8 6v12 M12 3v18 M16 7v10 M20 10v4",
    "M6 20v-8 M12 20V5 M18 20v-11 M3 8h3 M9 8h1 M14 8h2 M20 8h1",
    "M13 7H5a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h9a2 2 0 0 0 2-2v-4 M12 12l9-9 M15 3h6v6"};
const char* kKind[kKinds] = {
    "M4 6h5v12H4z M15 6h5v12h-5z M12 3v18",
    "M13 2L5 13h6l-1 9 8-12h-6z",
    "M3 5h18v14H3z M8 9h8 M12 9v7",
    "M4 5h16v10H10l-4 4v-4H4z",
    "M12 20s-7-4.5-7-10a4 4 0 0 1 7-2.5A4 4 0 0 1 19 10c0 5.5-7 10-7 10z",
    "M4 9h3l4-4v14l-4-4H4z M15 9l5 6 M20 9l-5 6"};
const char* kSound[kSounds] = {
    "M12 3v4 M12 17v4 M3 12h4 M17 12h4 M5.6 5.6l2.8 2.8 M15.6 15.6l2.8 2.8 M5.6 18.4l2.8-2.8 M15.6 8.4l2.8-2.8",
    "M5 17h14v-3c-4 0-6-2-7-6H8l-3 4z",
    "M3 8c3-3 6 3 9 0s6 3 9 0 M3 13c3-3 6 3 9 0s6 3 9 0 M3 18c3-3 6 3 9 0s6 3 9 0",
    "M4 5h16v10H10l-4 4v-4H4z",
    "M9 18V6l10-2v12 M9 18a2.5 2.5 0 1 1-5 0a2.5 2.5 0 1 1 5 0 M19 16a2.5 2.5 0 1 1-5 0a2.5 2.5 0 1 1 5 0"};
const char* kPic[] = {
    "M8.5 7a2.5 2.5 0 1 1-5 0a2.5 2.5 0 1 1 5 0 M8.5 17a2.5 2.5 0 1 1-5 0a2.5 2.5 0 1 1 5 0 M8 8.5L20 18 M8 15.5L20 6",
    "M12 3v9 M8 8l4 4 4-4 M4 16h16 M7 20h10",
    "M2 12s4-6 10-6 10 6 10 6-4 6-10 6S2 12 2 12z M15 12a3 3 0 1 1-6 0a3 3 0 1 1 6 0",
    "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3",
    "M12 5v14 M5 12h14",
    "M3 19L20 5v14z",
    "M3 17c4 0 5-10 9-10s4 6 9 6",
    "M5 12.5l4.5 4.5L19 7",
    "M5 7h14 M9 7V4h6v3 M7 7l1 13h8l1-13",
    "M4 5h16v14H4z M10 9v6l5-3z"};

void line(SkCanvas* c, const char* d, const SkRect& r, SkColor ink) {
  static std::map<const char*, SkPath> made;  // UI thread only
  auto it = made.find(d);
  if (it == made.end()) it = made.emplace(d, SkParsePath::FromSVGString(d).value_or(SkPath())).first;
  SkPaint p;
  p.setColor(ink);
  p.setAntiAlias(true);
  p.setStroke(true);
  p.setStrokeWidth(r.width() < 15 ? 2.1f : 1.75f);
  p.setStrokeCap(SkPaint::kRound_Cap);
  p.setStrokeJoin(SkPaint::kRound_Join);
  c->save();
  c->translate(r.left(), r.top());
  c->scale(r.width() / 24, r.height() / 24);
  c->drawPath(it->second, p);
  c->restore();
}
}  // namespace

void drawIcon(SkCanvas* c, Step s, const SkRect& r, SkColor ink) { line(c, kStep[(int)s], r, ink); }
void drawIcon(SkCanvas* c, Kind k, const SkRect& r, SkColor ink) { line(c, kKind[(int)k], r, ink); }
void drawIcon(SkCanvas* c, Sound s, const SkRect& r, SkColor ink) { line(c, kSound[(int)s], r, ink); }
void drawIcon(SkCanvas* c, Pic p, const SkRect& r, SkColor ink) { line(c, kPic[(int)p], r, ink); }

}  // namespace fn::video
