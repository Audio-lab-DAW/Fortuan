// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Vocal window's rap grid (parts.h). One bar a row in steps of a quarter beat, or a third for triplets. A
// syllable is a block: its colour is its rhyme, a tall one has an accent. Kick and snare of the song stand above.
#include <algorithm>
#include <cmath>

#include "core/ui/theme.h"
#include "core/ui/view.h"
#include "include/core/SkRRect.h"
#include "vocal/parts.h"

namespace fn::vocal {

namespace {
constexpr float kLeft = 40, kRight = 6, kTop = 18, kFoot = 3, kHeadRoom = 9, kPadX = 5, kMark = 8;
SkColor tallInk() { return 0xff15161a; }  // colour: the syllable on a tall block, dark on the bright rhyme colours
SkColor ghostInk() { return 0xb0ffb35c; }   // colour: an idea under the pointer, seen through
}  // namespace

void drumMark(SkCanvas* c, bool snare, float left, float middle, float size, SkColor color) {
  if (snare) c->drawRect(SkRect::MakeXYWH(left, middle - size / 2, size, size), fill(color));
  else c->drawCircle(left + size / 2, middle, size / 2 + .5f, fill(color));
}

void DrumKey::paint(SkCanvas* c, const ui::Ctx& x) {
  const SkColor ink = ui::withAlpha(x.th.ink, M.drums.real ? .85f : .4f), word = M.drums.real ? x.th.lab : x.th.mut;
  const float mid = bounds().height() / 2;
  drumMark(c, false, 6, mid, kMark, ink);
  say(c, x, "Kick", 19, mid + 4, x.th.fs2, word);
  drumMark(c, true, 58, mid, kMark, ink);
  say(c, x, "Snare", 71, mid + 4, x.th.fs2, word);
}

// ---------------------------------------------------------------------------------------------------- places
int FlowGrid::steps() const { return std::max(1, (int)std::lround(M.bar * (fTriplet ? 3 : 4))); }
int FlowGrid::bars() const { return std::max(1, (int)std::ceil(M.len / M.bar - 1e-6)); }
int FlowGrid::barOf(double beat) const { return (int)std::floor(beat / M.bar + 1e-6); }
float FlowGrid::xOf(double inBar) const { return kLeft + (float)(inBar / M.bar) * (bounds().width() - kLeft - kRight); }
float FlowGrid::stepWide() const { return (bounds().width() - kLeft - kRight) / (float)steps(); }
float FlowGrid::rowTall() const { return (bounds().height() - kTop) / (float)kRows; }
float FlowGrid::rowTop(int bar) const { return kTop + (float)(bar - fFirst) * rowTall(); }

SkRect FlowGrid::blockRect(int i) const {
  if (i < 0 || i >= (int)M.notes.size()) return SkRect::MakeEmpty();
  const vox::Sung& n = M.notes[(size_t)i];
  const int r = barOf(n.b);
  if (r < fFirst || r >= fFirst + kRows) return SkRect::MakeEmpty();
  const double in = n.b - r * M.bar;
  const float left = xOf(in) + 1, end = xOf(M.bar);
  float right = std::min(end, xOf(in + n.l) - 1);
  // a very short one grows into the free room behind it until its syllable can be read
  const float want = (size_t)i < fWide.size() ? fWide[(size_t)i] + 2 * kPadX : 0;
  if ((right - left) < want * .75f) {
    float room = end;
    if ((size_t)i + 1 < M.notes.size() && barOf(M.notes[(size_t)i + 1].b) == r) room = xOf(M.notes[(size_t)i + 1].b - r * M.bar);
    right = std::max(right, std::min(left + want, room));
  }
  right = std::max(right, left + 6);
  const float rh = rowTall(), foot = rowTop(r) + rh - kFoot, tall = rh - kFoot - kHeadRoom;
  return SkRect::MakeLTRB(left, foot - (n.acc ? tall : std::round(tall * .64f)), right, foot);
}
// a block is caught in the whole height of its row, so a click hits it before and after it grows or shrinks
int FlowGrid::hit(SkPoint p) const {
  for (int i = (int)M.notes.size() - 1; i >= 0; --i) {
    const SkRect r = blockRect(i);
    if (r.isEmpty()) continue;
    const float top = rowTop(barOf(M.notes[(size_t)i].b));
    if (p.x() >= r.left() - 1 && p.x() < r.right() && p.y() >= top && p.y() < top + rowTall()) return i;
  }
  return -1;
}
void FlowGrid::showBar(int first) {
  const int to = std::clamp(first, 0, std::max(0, bars() - kRows));
  if (to != fFirst) endWord(true), fFirst = to, invalidate();
}
bool FlowGrid::scroll(const ScrollEvent& e, SkPoint) {
  if (bars() <= kRows) return false;
  fWheel -= e.dy;
  const int by = (int)(fWheel / 24);
  if (by) fWheel -= (float)by * 24, showBar(fFirst + by);
  return true;
}

void FlowGrid::changed() {
  if (fHold.note < 0) fTriplet = vox::tripletGrid(M.notes);  // the steps hold still while a block is dragged
  fFirst = std::clamp(fFirst, 0, std::max(0, bars() - kRows));
  const std::vector<std::vector<int>> groups = vox::rhymeGroups(vox::linesOf(M.text, &M.said), &M.said);
  fGroup.assign(M.notes.size(), -1);
  for (size_t i = 0; i < M.notes.size(); ++i) {
    const vox::Sung& n = M.notes[i];
    if (n.sung && n.line >= 0 && n.line < (int)groups.size() && n.wi >= 0 && n.wi < (int)groups[(size_t)n.line].size()) fGroup[i] = groups[(size_t)n.line][(size_t)n.wi];
  }
  fLaid = false;
  if (fField && fFieldNote >= (int)M.notes.size()) endWord(false);
  invalidate();
}

// ---------------------------------------------------------------------------------------------------- the picture
void FlowGrid::paint(SkCanvas* c, const ui::Ctx& x) {
  useOverlay();
  const float size = x.th.fs3 + 1;
  const SkColor ink = ui::inkOn(x.th.display);  // the grid lies on a screen, dark in a light theme too
  if (!fLaid) {
    fLaid = true;
    fWide.assign(M.notes.size(), 0);
    for (size_t i = 0; i < M.notes.size(); ++i) fWide[i] = saidWidth(x, M.notes[i].text, size, 600);
  }
  const SkRect b = bounds();
  c->drawRRect(SkRRect::MakeRectXY(b, x.th.radius, x.th.radius), fill(x.th.display));
  c->save();
  c->clipRect(b);
  const float rh = rowTall(), end = xOf(M.bar);
  const int n = bars(), per = steps();
  const double beat = M.bar / per;
  const int rows = std::min(kRows, n - fFirst);
  const float foot = kTop + (float)rows * rh;
  // every other beat is shaded, a line at each step, a stronger one at each beat
  for (int k = 0; k < (int)std::ceil(M.bar - 1e-6); k += 2)
    c->drawRect(SkRect::MakeLTRB(xOf(k), kTop, std::min(end, xOf(k + 1)), foot), fill(ui::withAlpha(ink, .045f)));
  for (int k = 0; k <= per; ++k) {
    const double at = k * beat;
    const bool onBeat = std::fabs(at - std::round(at)) < .01;
    c->drawRect(SkRect::MakeXYWH(std::round(xOf(at)), kTop, 1, foot - kTop), fill(ui::withAlpha(ink, onBeat ? .2f : .07f)));
  }
  // kick and snare: above the grid those of the first bar in sight; a bar with others shows its own
  auto marksOf = [&](int bar) {
    std::vector<std::pair<int, bool>> o;  // place in the bar in 96ths of a beat
    for (const song::vocals::DrumMark& d : M.drums.at)
      if (barOf(d.b) == bar) o.push_back({(int)std::lround((d.b - bar * M.bar) * 96), d.snare});
    return o;
  };
  const SkColor mark = ui::withAlpha(ink, M.drums.real ? .85f : .3f);
  auto marks = [&](const std::vector<std::pair<int, bool>>& v, float middle, float size_) {
    int last = -1;
    for (const auto& [at, snare] : v) {
      drumMark(c, snare, xOf(at / 96.0) + 1 + (at == last ? size_ + 2 : 0), middle, size_, mark);
      last = at;
    }
  };
  const auto top = marksOf(fFirst);
  marks(top, kTop / 2, kMark);
  for (int r = 0; r < rows; ++r) {
    const int bar = fFirst + r;
    const float y = rowTop(bar);
    c->drawRect(SkRect::MakeXYWH(0, std::round(y), b.width(), 1), fill(ui::withAlpha(ink, .2f)));
    say(c, x, "Bar " + std::to_string(bar + 1), 8, y + rh / 2 + 4, x.th.fs1, ui::withAlpha(ink, .6f));
    if (const auto own = marksOf(bar); own != top) marks(own, y + 5, 5);
    if ((bar + 1) * M.bar > M.len + 1e-6) c->drawRect(SkRect::MakeLTRB(xOf(M.len - bar * M.bar), y, end, y + rh), fill(ui::withAlpha(x.th.display, .7f)));
  }

  const int at = noteAt(M, M.beat);
  const SkColor plain = ui::mix(x.th.accent, x.th.mut, .45f);
  for (int i = 0; i < (int)M.notes.size(); ++i) {
    const vox::Sung& q = M.notes[(size_t)i];
    const SkRect r = blockRect(i);
    if (r.isEmpty()) continue;
    const int group = (size_t)i < fGroup.size() ? fGroup[(size_t)i] : -1;
    const SkColor col = group >= 0 ? rhymeTint(group) : plain;
    const SkColor ground = q.acc ? col : ui::mix(col, x.th.display, .34f);
    c->drawRRect(SkRRect::MakeRectXY(r, 3, 3), fill(i == at ? ui::mix(SK_ColorWHITE, col, .45f) : ground));
    if (i == at) c->drawRRect(SkRRect::MakeRectXY(r.makeInset(1, 1), 2, 2), stroke(SK_ColorWHITE, 2));
    else if (!q.acc) c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(r.left(), r.top(), r.right(), r.top() + 3), 1.5f, 1.5f), fill(col));  // its rhyme colour, clear on a low block too
    if (!q.text.empty()) {
      const float wide = (size_t)i < fWide.size() ? fWide[(size_t)i] : 0, room = r.width() - 2 * kPadX;
      c->save();
      c->clipRect(r);
      c->translate(r.left() + (wide > room ? std::max(2.f, kPadX - (wide - room) / 2) : kPadX), r.centerY() + size * .36f);
      if (wide > room) c->scale(std::max(.3f, (r.width() - 4) / wide), 1);
      say(c, x, q.text, 0, 0, size, q.acc || i == at ? tallInk() : ink, 600);
      c->restore();
    }
    if (i == M.sel) c->drawRRect(SkRRect::MakeRectXY(r.makeOutset(1.5f, 1.5f), 4, 4), stroke(ink, 2));
  }
  for (const vox::Sung& q : M.ghost) {
    const int r = barOf(q.b);
    if (r < fFirst || r >= fFirst + rows) continue;
    const double in = q.b - r * M.bar;
    const float y = rowTop(r) + rh - kFoot;
    c->drawRect(SkRect::MakeLTRB(xOf(in) + 1, y - 5, std::max(xOf(in) + 7, std::min(end, xOf(in + q.l) - 1)), y), fill(ghostInk()));
  }
  if (n > kRows) {  // where the four rows are among all bars
    const float h = foot - kTop;
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(b.width() - 4, kTop + h * (float)fFirst / (float)n, 3, h * kRows / (float)n), 1.5f, 1.5f), fill(ui::withAlpha(ink, .35f)));
  }
  c->restore();
}

void FlowGrid::paintOverlay(SkCanvas* c, const ui::Ctx& x) {
  if (M.beat < 0) return;
  const int r = barOf(M.beat);
  if (r < fFirst || r >= fFirst + kRows) return;
  const float px = ui::LinePos::snap(this, xOf(M.beat - r * M.bar));
  const SkColor ink = ui::inkOn(x.th.display);
  c->drawRect(ui::LinePos::line(this, px, 1.5f, rowTop(r), rowTop(r) + rowTall()), fill(ink));
}

void FlowGrid::beatMoved(double was) {
  if (M.beat >= 0 && fHold.note < 0) {  // the row that sounds comes into sight
    const int r = barOf(M.beat);
    if (r < fFirst || r >= fFirst + kRows) showBar(r);
  }
  const int a = noteAt(M, was), b = noteAt(M, M.beat);
  if (a != b)
    for (int i : {a, b})
      if (const SkRect r = blockRect(i); !r.isEmpty()) invalidate(r.makeOutset(3, 3));
  auto px = [&](double beat) { return beat < 0 ? -1L : std::lround(xOf(beat - barOf(beat) * M.bar) * pixelScale()); };
  if (px(was) != px(M.beat) || (was < 0) != (M.beat < 0) || barOf(std::max(0.0, was)) != barOf(std::max(0.0, M.beat))) overlayMoved();
}

// ---------------------------------------------------------------------------------------------------- the hand
FlowGrid::Hold FlowGrid::hold(int i) const {
  return {i, M.notes[(size_t)i].b, M.notes[(size_t)i].l, i > 0 ? M.notes[(size_t)i - 1].l : 0};
}
bool FlowGrid::slide(const Hold& h, int by) {
  const int i = h.note;
  if (i < 0 || i >= (int)M.notes.size() || !onMove) return false;
  const double st = M.bar / steps();
  const bool before = i > 0, behind = (size_t)i + 1 < M.notes.size();
  const double lo = before ? M.notes[(size_t)i - 1].b + st : 0, next = behind ? M.notes[(size_t)i + 1].b : M.len, hi = next - st;
  while (by && (h.b + by * st < lo - 1e-6 || h.b + by * st > hi + 1e-6)) by += by > 0 ? -1 : 1;
  const double at = h.b + by * st, len = std::min(h.l, next - at);
  bool did = false;
  if (before) {  // the note before ends where this one begins now
    const vox::Sung p = M.notes[(size_t)i - 1];
    const double pl = std::min(h.prevL, at - p.b);
    if (std::fabs(pl - p.l) > 1e-6) onMove(i - 1, p.b, pl, (int)std::lround(p.m)), did = true;
  }
  const vox::Sung n = M.notes[(size_t)i];
  if (std::fabs(at - n.b) > 1e-6 || std::fabs(len - n.l) > 1e-6) onMove(i, at, len, (int)std::lround(n.m)), did = true;
  return did;
}

Cursor FlowGrid::cursorAt(SkPoint p, uint32_t) const { return fHold.note >= 0 && fMoved ? Cursor::Grabbing : hit(p) >= 0 ? Cursor::Grab : Cursor::None; }

bool FlowGrid::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind == PointerEvent::Down) {
    if (e.button != 0) return true;
    focus();
    endWord(true);
    const int i = hit(p);
    fHold = {};
    if (i >= 0 && e.clicks >= 2) {
      if (std::exchange(fTapped, -1) == i && onAccentBack) onAccentBack();
      editWord(i);
      return true;
    }
    fTapped = -1;
    if (i < 0) {
      if (onSelect) onSelect(-1);
      return true;
    }
    fHold = hold(i);
    fDownX = p.x();
    fMoved = fEdited = false;
    if (onSelect) onSelect(i);
    return true;
  }
  if (e.kind == PointerEvent::Move && fHold.note >= 0) {
    if (!fMoved && std::fabs(p.x() - fDownX) < 4) return true;
    fMoved = true;
    fEdited |= slide(fHold, (int)std::lround((p.x() - fDownX) / std::max(1.f, stepWide())));
    return true;
  }
  if (e.kind == PointerEvent::Up && fHold.note >= 0) {
    const int i = fHold.note;
    fHold = {};
    if (fEdited && onDone) onDone();
    else if (!fMoved && onAccent && i < (int)M.notes.size()) {
      fTapped = i;
      onAccent(i);
    }
    changed();
    return true;
  }
  return fHold.note >= 0;
}

bool FlowGrid::key(const KeyEvent& e) {
  if (!e.down || M.sel < 0 || M.sel >= (int)M.notes.size() || (e.mods & (kPrimary | kAlt))) return false;
  if (e.key == Key::Delete || e.key == Key::Backspace) {
    if (onDelete) onDelete();
  } else if (e.key == Key::Escape) {
    if (onSelect) onSelect(-1);
  } else if (e.key == Key::Enter) {
    editWord(M.sel);
  } else if (e.key == Key::Left || e.key == Key::Right) {
    if (slide(hold(M.sel), e.key == Key::Left ? -1 : 1) && onDone) onDone();
    if (M.sel >= 0 && M.sel < (int)M.notes.size())
      if (const int r = barOf(M.notes[(size_t)M.sel].b); r < fFirst || r >= fFirst + kRows) showBar(r);
  } else {
    return false;
  }
  return true;
}

void FlowGrid::editWord(int i) {
  if (i < 0 || i >= (int)M.notes.size() || !onWord) return;
  endWord(true);
  for (size_t k = children().size(); k-- > 0;)  // the field of the time before
    removeChild(children()[k].get());
  if (onSelect) onSelect(i);
  auto* f = add<WordField>(wordOf(M, i));
  const SkRect r = blockRect(i);
  const float y = r.top() >= 27 ? r.top() - 27 : r.bottom() + 1;
  f->placeNow(SkRect::MakeXYWH(std::clamp(r.left(), 0.f, std::max(0.f, bounds().width() - 126)), y, 126, 26));
  fField = f;
  fFieldNote = i;
  f->onEnter = [this](const std::string&) { endWord(true); };
  f->done = [this](bool keep) { endWord(keep); };
  f->selectAll();
  f->focus();
}
void FlowGrid::endWord(bool keep) {
  if (!fField) return;
  ui::TextField* f = fField;
  const int note = fFieldNote;
  const std::string to = f->value();
  fField = nullptr;
  fFieldNote = -1;
  // the field may be in the middle of its own key or focus call: it goes after it
  f->setHidden(true);
  if (keep && !to.empty() && onWord) onWord(note, to);
}

}  // namespace fn::vocal
