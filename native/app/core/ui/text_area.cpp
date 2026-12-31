// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the text field of several lines (see text_area.h).
#include "core/ui/text_area.h"

#include <algorithm>
#include <cmath>

#include "core/ui/text_index.h"
#include "core/ui/theme.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"
#include "modules/skparagraph/include/Paragraph.h"

namespace fn::ui {
namespace {
namespace tl = skia::textlayout;
SkPaint fillOf(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
bool blank(char c) { return c == ' ' || c == '\n'; }
size_t wordBack(const std::string& s, size_t i) {
  while (i > 0 && blank(s[i - 1])) --i;
  while (i > 0 && !blank(s[i - 1])) --i;
  return i;
}
size_t wordOn(const std::string& s, size_t i) {
  while (i < s.size() && blank(s[i])) ++i;
  while (i < s.size() && !blank(s[i])) ++i;
  return i;
}
}  // namespace

TextArea::TextArea(std::string text, std::string ph, float w, float h, size_t most) : fPlaceholder(std::move(ph)), fMost(most) {
  cursor = Cursor::Text;
  width(w).height(h);
  setValue(text);
}

void TextArea::setValue(const std::string& t) {
  fText = t;
  fCaret = fAnchor = t.size();
  fComp.clear();
  fUndo.clear();
  fRedo.clear();
  fTypedLast = false;
  fLines.clear();
  fFollow = true;
  invalidate();
}

std::string TextArea::selected() const {
  const size_t a = std::min(fCaret, fAnchor), b = std::max(fCaret, fAnchor);
  return fText.substr(a, b - a);
}

std::string TextArea::shown() const {
  std::string s = fText;
  s.insert(fCaret, fComp);
  return s;
}

void TextArea::build(const Ctx& x) {
  if (!fLines.empty()) return;
  const std::string s = shown();
  TextStyle st;
  st.size = fontSize > 0 ? fontSize : x.th.fs2;
  st.color = x.th.ink;
  st.tabular = false;
  const float w = std::max(20.f, bounds().width() - 2 * kPad - 4);
  float y = 0;
  for (size_t i = 0;;) {
    const size_t e = std::min(s.find('\n', i), s.size());
    Line l{i, e, y, 0, x.text.layout(e > i ? s.substr(i, e - i) : std::string(" "), st, w)};
    l.h = l.p->getHeight();
    y += l.h;
    fLines.push_back(std::move(l));
    if (e >= s.size()) break;
    i = e + 1;
  }
  fTall = y;
}

SkRect TextArea::caretBox(size_t i) const {
  const std::string s = shown();
  for (const Line& l : fLines) {
    if (i > l.to) continue;
    const size_t k = i - std::min(i, l.from);
    const std::string in = s.substr(l.from, l.to - l.from);
    if (!k || in.empty()) {
      const auto r = in.empty() ? std::vector<tl::TextBox>() : l.p->getRectsForRange(0, (unsigned)u8to16(in, nextChar(in, 0)), tl::RectHeightStyle::kMax, tl::RectWidthStyle::kTight);
      return SkRect::MakeXYWH(0, l.top, 0, r.empty() ? l.h : r[0].rect.height());
    }
    const auto r = l.p->getRectsForRange((unsigned)u8to16(in, prevChar(in, k)), (unsigned)u8to16(in, k), tl::RectHeightStyle::kMax, tl::RectWidthStyle::kTight);
    if (r.empty()) return SkRect::MakeXYWH(0, l.top, 0, l.h);
    const SkRect b = r.back().rect;
    return SkRect::MakeXYWH(b.right(), l.top + b.top(), 0, b.height());
  }
  return SkRect::MakeXYWH(0, 0, 0, 15);
}

size_t TextArea::indexAt(SkPoint p) const {
  if (fLines.empty()) return fText.size();
  const Line* l = &fLines.back();
  for (const Line& q : fLines) if (p.y() < q.top + q.h) { l = &q; break; }
  const std::string in = fText.substr(std::min(l->from, fText.size()), l->to - l->from);
  const auto at = l->p->getGlyphPositionAtCoordinate(p.x(), std::clamp(p.y() - l->top, 0.f, l->h - 1));
  return std::min(l->from + u16to8(in, (size_t)std::max(0, at.position)), std::min(l->to, fText.size()));
}

void TextArea::clampScroll() { fScroll = std::clamp(fScroll, 0.f, std::max(0.f, fTall - inner())); }

void TextArea::toCaret() {
  const SkRect b = caretBox(fCaret + fComp.size());
  if (b.top() < fScroll) fScroll = b.top();
  if (b.bottom() > fScroll + inner()) fScroll = b.bottom() - inner();
}

void TextArea::paint(SkCanvas* c, const Ctx& x) {
  const Theme& t = x.th;
  const SkRect r = bounds();
  const float rad = ctlCorner(4);
  c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), fillOf(fieldBg(t)));
  SkPaint edge = fillOf(focused() ? typingEdge(t) : t.line);
  edge.setStyle(SkPaint::kStroke_Style);
  edge.setStrokeWidth(1);
  c->drawRRect(SkRRect::MakeRectXY(r.makeInset(0.5f, 0.5f), rad, rad), edge);
  build(x);
  if (fFollow) toCaret();
  fFollow = false;
  clampScroll();
  c->save();
  c->clipRect(r.makeInset(2, 2));
  c->translate(kPad, kPad - std::round(fScroll));
  if (fText.empty() && fComp.empty()) {
    TextStyle st;
    st.size = fontSize > 0 ? fontSize : t.fs2;
    st.color = t.mut;
    x.text.layout(fPlaceholder, st, r.width() - 2 * kPad)->paint(c, 0, 0);
  }
  const size_t a = std::min(fCaret, fAnchor), b = std::max(fCaret, fAnchor);
  const std::string s = shown();
  for (const Line& l : fLines) {
    if (l.top + l.h < fScroll - kPad || l.top > fScroll + r.height()) continue;
    const std::string in = s.substr(l.from, l.to - l.from);
    auto over = [&](size_t f, size_t to, auto&& draw) {  // a stretch of the text on this line
      f = std::clamp(f, l.from, l.to) - l.from;
      to = std::clamp(to, l.from, l.to) - l.from;
      if (f < to) for (auto& q : l.p->getRectsForRange((unsigned)u8to16(in, f), (unsigned)u8to16(in, to), tl::RectHeightStyle::kMax, tl::RectWidthStyle::kTight)) draw(q.rect.makeOffset(0, l.top));
    };
    if (a != b && fComp.empty()) over(a, b, [&](const SkRect& q) { c->drawRect(q, fillOf(withAlpha(t.accent, focused() ? 0.38f : 0.18f))); });
    if (!in.empty()) l.p->paint(c, 0, l.top);
    if (!fComp.empty()) over(fCaret, fCaret + fComp.size(), [&](const SkRect& q) { c->drawRect(SkRect::MakeLTRB(q.left(), q.bottom() - 1, q.right(), q.bottom()), fillOf(t.ink)); });
  }
  if (focused() && fCaretOn) {
    const SkRect q = caretBox(fCaret + fComp.size());
    c->drawRect(SkRect::MakeXYWH(std::min(std::round(q.left()), r.width() - 2 * kPad) - 0.5f, q.top(), 1.25f, q.height()), fillOf(t.ink));
  }
  c->restore();
  if (fTall > inner() + 1) {  // how far down it is
    const float room = r.height() - 6, h = std::max(18.f, room * inner() / fTall), y = 3 + (room - h) * fScroll / (fTall - inner());
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(r.right() - 6, y, 3, h), 1.5f, 1.5f), fillOf(withAlpha(t.ink, 0.25f)));
  }
}

void TextArea::blinkRestart() {
  fCaretOn = true;
  if (focused()) wakeAt(now() + 0.53);
  invalidate();
  if (focused() && window() && !fLines.empty()) {  // the input method's candidate window goes next to the caret
    const SkRect w = winRect(), q = caretBox(fCaret);
    const float z = window()->zoom();
    window()->host().setTextInputRect((w.x() + kPad + q.left()) * z, (w.y() + kPad + q.top() - fScroll) * z, 2 * z, q.height() * z);
  }
}

void TextArea::wake(double t) {
  if (!focused()) return;
  fCaretOn = !fCaretOn;
  invalidate();
  wakeAt(t + 0.53);
}

void TextArea::focusChanged() {
  if (!focused() && !fComp.empty()) { fComp.clear(); fLines.clear(); }
  blinkRestart();
}

void TextArea::changed() {
  fLines.clear();
  fFollow = true;
  fGoalX = -1;
  blinkRestart();
  if (onChange) onChange(fText);
}

void TextArea::replaceSel(std::string s, bool typed) {
  const size_t a = std::min(fCaret, fAnchor), b = std::max(fCaret, fAnchor);
  if (a == b && s.empty()) return;
  const size_t left = fMost - std::min(fMost, u8to16(fText, fText.size()) - u8to16(selected(), b - a));
  if (u8to16(s, s.size()) > left) {
    size_t n = u16to8(s, left);
    if (u8to16(s, n) > left) n = prevChar(s, n);  // never half of a character
    s.resize(n);
    if (s.empty() && a == b) return;
  }
  if (!typed || !fTypedLast || a != b || blank(s.empty() ? ' ' : s[0])) {
    fUndo.push_back({fText, fCaret});
    if (fUndo.size() > 200) fUndo.erase(fUndo.begin());
  }
  fTypedLast = typed;
  fRedo.clear();
  fText.replace(a, b - a, s);
  fCaret = fAnchor = a + s.size();
  changed();
}

bool TextArea::pointer(const PointerEvent& e, SkPoint p) {
  const SkPoint q{p.x() - kPad, p.y() - kPad + fScroll};
  if (e.kind == PointerEvent::Down && e.button == 0) {
    if (!fComp.empty()) return true;
    const size_t i = indexAt(q);
    if (e.clicks == 2) {
      fAnchor = i;
      while (fAnchor > 0 && !blank(fText[fAnchor - 1])) --fAnchor;
      fCaret = i;
      while (fCaret < fText.size() && !blank(fText[fCaret])) ++fCaret;
    } else if (e.clicks >= 3) {
      fAnchor = i;
      while (fAnchor > 0 && fText[fAnchor - 1] != '\n') --fAnchor;
      fCaret = std::min(fText.find('\n', i), fText.size());
    } else {
      fCaret = i;
      if (!(e.mods & kShift)) fAnchor = i;
      fDrag = true;
    }
    fGoalX = -1;
    fTypedLast = false;
    blinkRestart();
    return true;
  }
  if (e.kind == PointerEvent::Move && fDrag) {
    fCaret = indexAt(q);
    fFollow = true;
    blinkRestart();
    return true;
  }
  if (e.kind == PointerEvent::Up) { fDrag = false; return true; }
  return false;
}

bool TextArea::scroll(const ScrollEvent& e, SkPoint) {
  const float was = fScroll;
  fScroll -= e.precise ? e.dy : e.dy * 40;
  clampScroll();
  if (fScroll != was) invalidate();
  return fTall > inner() + 1;
}

bool TextArea::key(const KeyEvent& e) {
  if (!e.down) return false;
  const bool sh = e.mods & kShift, prim = e.mods & kPrimary, word = e.mods & kAlt;
  if (!fComp.empty()) return true;  // the input method owns the keys while composing
  auto move = [&](size_t to, bool keepX = false) {
    if (!sh && fCaret != fAnchor && (e.key == Key::Left || e.key == Key::Right) && !prim && !word)
      to = e.key == Key::Left ? std::min(fCaret, fAnchor) : std::max(fCaret, fAnchor);
    fCaret = to;
    if (!sh) fAnchor = to;
    if (!keepX) fGoalX = -1;
    fFollow = true;
    fTypedLast = false;
    blinkRestart();
    return true;
  };
  auto level = [&](float x, int d) -> size_t {  // the place at x, d lines on from the caret's
    const SkRect b = caretBox(fCaret);
    const float y = d < 0 ? b.top() - 2 : d > 0 ? b.bottom() + 2 : b.centerY();
    if (y < 0) return 0;
    if (y > fTall) return fText.size();
    return indexAt({x, y});
  };
  switch (e.key) {
    case Key::Left: return move(prim ? level(0, 0) : word ? wordBack(fText, fCaret) : prevChar(fText, fCaret));
    case Key::Right: return move(prim ? level(1e5f, 0) : word ? wordOn(fText, fCaret) : nextChar(fText, fCaret));
    case Key::Home: return move(level(0, 0));
    case Key::End: return move(level(1e5f, 0));
    case Key::Up: case Key::Down:
      if (prim) return move(e.key == Key::Up ? 0 : fText.size());
      if (fGoalX < 0) fGoalX = caretBox(fCaret).left();
      return move(level(fGoalX, e.key == Key::Up ? -1 : 1), true);
    case Key::Backspace:
      if (fCaret == fAnchor) fAnchor = word ? wordBack(fText, fCaret) : prim ? level(0, 0) : prevChar(fText, fCaret);
      replaceSel("");
      return true;
    case Key::Delete:
      if (fCaret == fAnchor) fAnchor = word ? wordOn(fText, fCaret) : nextChar(fText, fCaret);
      replaceSel("");
      return true;
    case Key::Enter:
      if (prim) { if (onSend) onSend(); }
      else replaceSel("\n");
      return true;
    default: break;
  }
  if (prim && window()) {
    Host& h = window()->host();
    if (e.key == Key::A) { fAnchor = 0; fCaret = fText.size(); fTypedLast = false; blinkRestart(); return true; }
    if (e.key == Key::C) { if (fCaret != fAnchor) h.setClipboardText(selected()); return true; }
    if (e.key == Key::X) { if (fCaret != fAnchor) { h.setClipboardText(selected()); replaceSel(""); } return true; }
    if (e.key == Key::V) {
      std::string s = h.clipboardText();
      s.erase(std::remove_if(s.begin(), s.end(), [](char ch) { return (unsigned char)ch < 0x20 && ch != '\n'; }), s.end());
      replaceSel(s);
      return true;
    }
    if (e.key == Key::Z || e.key == Key::Y) {  // its own steps: never the song's while one writes
      const bool back = e.key == Key::Z && !sh;
      auto &from = back ? fUndo : fRedo, &to = back ? fRedo : fUndo;
      if (from.empty()) return true;
      to.push_back({fText, fCaret});
      fText = from.back().text;
      fCaret = fAnchor = from.back().caret;
      from.pop_back();
      fTypedLast = false;
      changed();
      return true;
    }
  }
  return false;
}

bool TextArea::text(const TextEvent& e) {
  if (e.composing) {
    if (fComp.empty() && fCaret != fAnchor) replaceSel("");
    fComp = e.utf8;
    fLines.clear();
    fFollow = true;
    blinkRestart();
    return true;
  }
  const bool was = !fComp.empty();
  fComp.clear();
  std::string s;
  for (char ch : e.utf8) if ((unsigned char)ch >= 0x20) s += ch;
  if (!s.empty()) replaceSel(s, true);
  else if (was) { fLines.clear(); invalidate(); }
  return true;
}

}  // namespace fn::ui
