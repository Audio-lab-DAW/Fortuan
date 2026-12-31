// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo's own controls (echo_cells.h).
#include "devices/echo_cells.h"

#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "core/ui/flat.h"
#include "core/ui/theme.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "modules/skparagraph/include/Paragraph.h"

namespace fn::dev {
using ui::cornered;

namespace {
constexpr float kLeadW = 16, kPad = 2, kWordW = 47, kWordH = 20, kSignW = 45, kSignH = 32, kLampW = 74, kLampH = 19;
constexpr SkColor kFault = 0xffffb02e;  // colour: a warning is amber in every theme, as on the meters
SkPaint fill(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
SkColor wellOf(const ui::Theme& t) { return t.light ? ui::shade(t.line, -0.06f) : t.display; }

// the six characters, 22 x 12 around the middle
void drawSign(SkCanvas* c, const std::string& s, SkPoint m, SkColor col) {
  if (drawCatchSign(c, s, m, col)) return;
  SkPaint p = fill(col);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(1.3f);
  p.setStrokeJoin(SkPaint::kRound_Join);
  p.setStrokeCap(SkPaint::kRound_Cap);
  const float x = m.x(), y = m.y();
  SkPathBuilder b;
  if (s == "Clean") {
    for (int i = 0; i <= 22; ++i) { const float a = y - 4.5f * std::sin((float)i / 22 * 12.566f); if (i) b.lineTo(x - 11 + (float)i, a); else b.moveTo(x - 11, a); }
  } else if (s == "Reel") {
    c->drawCircle(x - 6, y, 4.6f, p); c->drawCircle(x + 6, y, 4.6f, p); c->drawCircle(x - 6, y, 1, p); c->drawCircle(x + 6, y, 1, p);
    b.moveTo(x - 6, y + 4.6f).lineTo(x + 6, y + 4.6f);
  } else if (s == "Worn") {  // a tape that wanders and has gaps
    for (int i = 0; i <= 22; ++i) { const float a = y + 2.6f * std::sin((float)i * .55f) + 1.6f * std::sin((float)i * 1.7f); if (i && i != 8 && i != 16) b.lineTo(x - 11 + (float)i, a); else b.moveTo(x - 11 + (float)i, a); }
  } else if (s == "Bucket") {  // handed on step by step, a little less each time
    static const float h[] = {9, 7.5f, 6, 4.5f, 3};
    for (int i = 0; i < 5; ++i) b.moveTo(x - 10 + 5.f * (float)i, y + 5).lineTo(x - 10 + 5.f * (float)i, y + 5 - h[i]);
    p.setStrokeWidth(2.6f);
  } else if (s == "Phone") {  // only the middle gets through
    b.moveTo(x - 11, y + 4.5f).lineTo(x - 6, y + 4.5f).lineTo(x - 3.5f, y - 4.5f).lineTo(x + 3.5f, y - 4.5f).lineTo(x + 6, y + 4.5f).lineTo(x + 11, y + 4.5f);
  } else if (s == "Oil") {
    b.moveTo(x, y - 6).cubicTo(x + 2, y - 2, x + 5, y, x + 5, y + 2.4f).cubicTo(x + 5, y + 5, x + 2.6f, y + 6, x, y + 6).cubicTo(x - 2.6f, y + 6, x - 5, y + 5, x - 5, y + 2.4f).cubicTo(x - 5, y, x - 2, y - 2, x, y - 6).close();
  } else if (s == "more") {
    ui::drawListArrow(c, m, col);
    return;
  }
  c->drawPath(b.detach(), p);
}
}  // namespace

bool echoCell(const std::string& k) { return std::any_of(std::begin(kEchoCells), std::end(kEchoCells), [&](const char* c) { return k == c; }); }

SkSize echoCellSize(const std::string& k) {
  if (k == "@use") return {5 * kWordW + 2 * kPad, kWordH + 2 * kPad};
  if (k == "@groove") return {4 * (kWordW + 3) + 2 * kPad, kWordH + 2 * kPad};
  if (k == "@snda" || k == "@sndb") return {5 * kSignW + 2 * kPad + kLeadW, 2 * kSignH + 2 * kPad};
  if (k == "@harm") return {4 * kSignW + 2 * kPad, 2 * kSignH + 2 * kPad};
  if (k == "@pads") return {4 * kSignW + 2 * kPad, 2 * kSignH + 2 * kPad};
  if (k == "@throw") return {58, 24};
  return {3 * kLampW + 2 * 4, kLampH};
}

// ------------------------------------------------------------------------------------------------- EchoStrip
EchoStrip::EchoStrip(std::string what, std::vector<Cell> cells, int perRow, SkColor color) : fWhat(std::move(what)), fCells(std::move(cells)), fPer(perRow), fColor(color) {
  cursor = Cursor::Point;
  fSigns = !fCells.empty() && !fCells[0].sign.empty();
  int places = 0;
  for (auto& q : fCells) places += q.wide;
  width((fSigns ? kSignW : perRow == 4 ? kWordW + 3 : kWordW) * (float)perRow + 2 * kPad).height((fSigns ? kSignH : kWordH) * std::ceil((float)places / (float)perRow) + 2 * kPad).shrink(0);
}

SkRect EchoStrip::cell(int i) const {
  int at = 0;
  for (int k = 0; k < i; ++k) at += fCells[(size_t)k].wide;
  const float w = (bounds().width() - 2 * kPad - fIn) / (float)fPer, h = fSigns ? kSignH : kWordH;
  return SkRect::MakeXYWH(kPad + fIn + w * (float)(at % fPer), kPad + h * (float)(at / fPer), w * (float)fCells[(size_t)i].wide, h);
}
int EchoStrip::at(SkPoint p) const {
  for (int i = 0; i < count(); ++i) if (cell(i).contains(p.x(), p.y())) return i;
  return -1;
}
void EchoStrip::lead(const std::string& s) { fLead = s; fIn = kLeadW; width(echoCellSize("@snda").width()); }
void EchoStrip::set(int on) { if (on != fOn) { fOn = on; invalidate(); } }
void EchoStrip::rename(int i, const std::string& name) { if (fCells[(size_t)i].name != name) { fCells[(size_t)i].name = name; invalidate(); } }
std::string EchoStrip::hintAt(SkPoint p) const { const int i = at(p); return i < 0 ? fWhat : fCells[(size_t)i].tip.empty() ? fCells[(size_t)i].name : fCells[(size_t)i].name + ": " + fCells[(size_t)i].tip; }

void EchoStrip::paint(SkCanvas* c, const ui::Ctx& x) {
  c->drawRRect(cornered(bounds(), 2), fill(wellOf(x.th)));
  if (!fLead.empty()) {
    auto t = x.text.paragraph(fLead, 13, fColor, 400, true);
    t->paint(c, kPad + fIn / 2 - t->getMaxIntrinsicWidth() / 2, bounds().centerY() - t->getHeight() / 2);
  }
  for (int i = 0; i < count(); ++i) {
    const SkRect r = cell(i);
    const bool on = i == fOn, hot = i == fHot && hovered();
    ui::drawChoiceCell(c, x.th, r, fColor, on, hot);
    const SkColor ink = on || hot ? x.th.ink : x.th.lab;
    auto t = x.text.paragraph(fCells[(size_t)i].name, 10.5f, ink, 400, on);
    const float w = t->getMaxIntrinsicWidth();
    if (fSigns && fCells[(size_t)i].sign == "more") {
      t->paint(c, r.centerX() - w / 2 - 6, r.centerY() - ui::kChoiceLift - t->getHeight() / 2);
      drawSign(c, "more", {r.centerX() + w / 2 + 3, r.centerY() - ui::kChoiceLift}, ink);
      continue;
    }
    if (fSigns) drawSign(c, fCells[(size_t)i].sign, {r.centerX(), r.top() + 9.5f}, on && !x.th.light ? ui::mix(fColor, SK_ColorWHITE, .55f) : ink);
    t->paint(c, r.centerX() - w / 2, fSigns ? r.bottom() - 4 - t->getHeight() : r.centerY() - ui::kChoiceLift - t->getHeight() / 2);
  }
}

bool EchoStrip::pointer(const PointerEvent& e, SkPoint p) {
  const int i = at(p);
  if (e.kind == PointerEvent::Move) { if (i != fHot) { fHot = i; invalidate(); } return false; }
  if (e.kind != PointerEvent::Down) return false;
  if (e.button == 1) { if (onMenu) onMenu({e.x, e.y}); return (bool)onMenu; }
  if (e.button != 0 || i < 0) return false;
  if (onPick) onPick(i);
  return true;
}

// ------------------------------------------------------------------------------------------------- HoldButton
HoldButton::HoldButton(std::string name, SkColor color) : fName(std::move(name)), fColor(color) {
  const SkSize z = echoCellSize("@throw");
  width(z.width()).height(z.height()).shrink(0);
  cursor = Cursor::Point;
}
void HoldButton::paint(SkCanvas* c, const ui::Ctx& x) {
  const SkRRect r = cornered(bounds(), 3);
  c->drawRRect(r, fill(fHeld ? fColor : ui::mix(x.th.btnTop, x.th.btnBot, hovered() ? .8f : .5f)));
  auto t = x.text.paragraph(fName, 11, fHeld ? ui::inkOn(fColor) : x.th.ink, 400, true);
  t->paint(c, bounds().centerX() - t->getMaxIntrinsicWidth() / 2, bounds().centerY() - t->getHeight() / 2);
}
bool HoldButton::pointer(const PointerEvent& e, SkPoint) {
  if (e.kind == PointerEvent::Down && e.button == 0) { fHeld = true; invalidate(); if (onHold) onHold(true); return true; }
  if (e.kind == PointerEvent::Move) return fHeld;
  if (e.kind == PointerEvent::Up && fHeld) { fHeld = false; invalidate(); if (onHold) onHold(false); return true; }
  return false;
}

// ------------------------------------------------------------------------------------------------- EchoLamps
EchoLamps::EchoLamps() {
  const SkSize z = echoCellSize("@lamps");
  width(z.width()).height(z.height()).shrink(0);
}
SkRect EchoLamps::cell(int i) const { return SkRect::MakeXYWH((kLampW + 4) * (float)i, 0, kLampW, kLampH); }
void EchoLamps::set(const float v[3]) {
  for (int i = 0; i < 3; ++i) {
    fV[i] = v[i];
    const bool lit = fLit[i] ? v[i] >= .92f : v[i] >= 1;  // it does not flicker on its edge
    if (lit == fLit[i] && std::fabs(std::min(v[i], 2.f) - fShown[i]) < .06f) continue;
    fLit[i] = lit;
    fShown[i] = std::min(v[i], 2.f);
    View::invalidate(cell(i));
  }
}
void EchoLamps::paint(SkCanvas* c, const ui::Ctx& x) {
  static const char* const kName[3] = {"Mud", "Crowded", "Mono"};
  for (int i = 0; i < 3; ++i) {
    const SkRect r = cell(i);
    const bool hot = i == fHot && hovered() && fLit[i];
    c->drawRRect(cornered(r, 2), fill(fLit[i] ? ui::mix(kFault, wellOf(x.th), hot ? .42f : .26f) : wellOf(x.th)));
    c->drawRect(SkRect::MakeXYWH(r.left(), r.bottom() - 2, r.width() * fShown[i] / 2, 2), fill(fLit[i] ? kFault : ui::withAlpha(x.th.ink, .3f)));
    auto t = x.text.paragraph(fLit[i] ? std::string(kName[i]) + ": Fix" : kName[i], 10.5f, fLit[i] ? x.th.ink : x.th.lab, 400, fLit[i]);
    t->paint(c, r.centerX() - t->getMaxIntrinsicWidth() / 2, r.centerY() - 1 - t->getHeight() / 2);
  }
}
bool EchoLamps::pointer(const PointerEvent& e, SkPoint p) {
  int i = -1;
  for (int k = 0; k < 3; ++k) if (cell(k).contains(p.x(), p.y())) i = k;
  if (e.kind == PointerEvent::Move) { if (i != fHot) { fHot = i; invalidate(); } return false; }
  if (e.kind != PointerEvent::Down || e.button != 0 || i < 0 || !fLit[i]) return false;
  if (onFix) onFix(i, fV[i]);
  return true;
}
std::string EchoLamps::hintAt(SkPoint p) const {
  static const char* const kSays[3] = {"Mud: low notes pile up in the echoes", "Crowded: echoes cover melody", "Mono: the echoes lose loudness on a mono speaker"};
  for (int k = 0; k < 3; ++k) if (cell(k).contains(p.x(), p.y())) return std::string(kSays[k]) + (fLit[k] ? ". Click to repair" : "");
  return "";
}

}  // namespace fn::dev
