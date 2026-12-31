// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "touchbar/cells.h"

#include <algorithm>
#include <cmath>

#include "arrange/draw_util.h"
#include "include/core/SkRRect.h"

namespace fn::tbar {
using ui::fillP;
namespace {
constexpr SkColor kInk = 0xffe9ebef, kQuiet = 0xff8b9099, kOnLit = 0xff101113, kEmpty = 0xff121317, kLine = 0xff4a4d55;  // colour: the strip is black glass in every theme
constexpr float kBarH = 10, kGrip = 3;

std::string fit(const ui::Ctx& x, std::string s, float w, float size) {
  if (ui::textW(x, s, size) <= w) return s;
  while (!s.empty() && ui::textW(x, s + "\u2026", size) > w) {
    do s.pop_back(); while (!s.empty() && ((unsigned char)s.back() & 0xc0) == 0x80);  // a whole letter
    if (!s.empty() && (unsigned char)s.back() >= 0xc0) s.pop_back();
  }
  return s.empty() ? s : s + "\u2026";
}
}  // namespace

SkRect CellPage::changed(const SkRect& room, float scale, double now, bool fresh) {
  fresh |= room != fRoom || scale != fScale;
  fRoom = room;
  fScale = scale;
  fDue = 0;
  if (!fresh && !fTouched && now >= fSeen && now - fSeen < kLook - 1e-3) { fDue = fSeen + kLook; return SkRect::MakeEmpty(); }
  fSeen = now;
  fTouched = false;
  std::vector<Cell> had = std::move(fCells);
  fCells.clear();
  build(fCells, now);
  if (moving()) fDue = now + kLook;
  if (fresh) return room;
  SkRect r = SkRect::MakeEmpty();
  for (size_t i = 0; i < std::max(had.size(), fCells.size()); ++i) {
    if (i < had.size() && i < fCells.size() && had[i] == fCells[i]) continue;
    if (i < had.size()) r.join(had[i].r);
    if (i < fCells.size()) r.join(fCells[i].r);
  }
  return r.intersect(room) ? r : SkRect::MakeEmpty();
}

void CellPage::paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float) {
  const float H = room.height();
  for (const Cell& k : fCells) {
    const SkRect& r = k.r;
    if (r.right() <= room.left() || r.left() >= room.right() || c->quickReject(r)) continue;
    if (k.look == Cell::Words) {
      ui::textAt(c, x, fit(x, k.name, r.width() - 4, 13), r.left() + 2, H / 2 + 4.7f, 13, k.dim ? kQuiet : k.col ? k.col : kInk);
      continue;
    }
    if (k.look == Cell::Button) {
      face(c, r, k.down);
      if (k.lit) c->drawRRect(SkRRect::MakeRectXY(r, 3, 3), fillP(k.col));
      const float w = k.lit && k.v >= 0 ? r.width() * k.v : 0;
      if (w > 0) c->drawRect(SkRect::MakeXYWH(r.left(), H - 3, w, 3), fillP(kOnLit));
      if (!k.lit && k.col) c->drawRect(SkRect::MakeXYWH(r.left(), H - 3, r.width(), 3), fillP(k.col));
      word(c, x, fit(x, k.name, r.width() - 8, 13), r.centerX(), H, 13, k.lit ? kOnLit : k.dim ? kQuiet : kInk);
      continue;
    }
    face(c, r, k.down);
    const SkRect bar = SkRect::MakeLTRB(r.left(), H - kBarH, r.right(), H);
    c->drawRect(bar, fillP(kEmpty));
    if (k.v >= 0) {
      const float at = r.left() + r.width() * k.v;
      c->drawRect(SkRect::MakeLTRB(r.left(), bar.top(), at, H), fillP(k.dim ? kLine : k.col));
      if (k.level > 0) c->drawRect(SkRect::MakeXYWH(r.left(), bar.top(), r.width() * k.level, 3), fillP(kInk));
      c->drawRect(SkRect::MakeXYWH(std::clamp(at - kGrip / 2, r.left(), r.right() - kGrip), bar.top() - 2, kGrip, kBarH + 2), fillP(kInk));
    }
    float vw = k.value.empty() ? 0 : ui::textW(x, k.value, 10.5f);
    if (!k.down && !k.dim && ui::textW(x, k.name, 11.5f) + vw + 16 > r.width()) vw = 0;  // the name goes first; under a finger the value does
    if (vw > 0) ui::textAt(c, x, k.value, r.right() - 5 - vw, 13, 10.5f, kQuiet);
    ui::textAt(c, x, fit(x, k.name, r.width() - 12 - (vw > 0 ? vw + 4 : 0), 11.5f), r.left() + 5, 13, 11.5f, k.dim ? kQuiet : kInk);
  }
}

const Cell* CellPage::at(float px) const {
  for (const Cell& k : fCells) if (k.look != Cell::Words && px >= k.r.left() - 2.5f && px < k.r.right() + 2.5f) return &k;
  return nullptr;
}

void SlidePage::down(float px) {
  fOn = true;
  fSlid = false;
  fDown = px;
  fWas = fSlide;
  const Cell* k = at(px);
  fHeld = k ? k->id : -1;
  fTouched = true;
}
void SlidePage::move(float px) {
  if (!fOn) return;
  if (!fSlid && std::fabs(px - fDown) < 8) return;
  fSlid = true;
  fHeld = -1;
  fSlide = std::clamp(fWas - (px - fDown), 0.f, std::max(0.f, fWide - fRoom.width()));
  fTouched = true;
}
void SlidePage::up() {
  const int id = fHeld;
  fHeld = -1;
  fOn = false;
  fTouched = true;
  if (id >= 0) picked(id);
}
void SlidePage::toView(float x, float w) {
  if (fOn) return;
  if (x < fSlide || x + w > fSlide + fRoom.width()) fSlide = x + w / 2 - fRoom.width() / 2;
  fSlide = std::clamp(fSlide, 0.f, std::max(0.f, fWide - fRoom.width()));
}

}  // namespace fn::tbar
