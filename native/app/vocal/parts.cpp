// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Vocal window's singers, words, ideas and stage (parts.h).
#include "vocal/parts.h"

#include <algorithm>
#include <cmath>

#include "core/ui/theme.h"
#include "core/ui/view.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/utils/SkParsePath.h"
#include "vocal/singer_look.h"
#include "vocals.h"

namespace fn::vocal {

int noteAt(const Model& m, double beat) {
  if (beat < 0) return -1;
  for (size_t i = 0; i < m.notes.size(); ++i)
    if (beat >= m.notes[i].b - 1e-6 && beat < m.notes[i].b + m.notes[i].l) return (int)i;
  return -1;
}

void say(SkCanvas* c, const ui::Ctx& x, const std::string& s, float left, float base, float size, SkColor color, int weight, int align) {
  const SkFont f = x.text.inter(weight, size);
  const float w = align ? utf8::width(f, s) : 0;
  utf8::draw(c, s, left - (align == 1 ? w / 2 : align == 2 ? w : 0), base, f, fill(color));
}
float saidWidth(const ui::Ctx& x, const std::string& s, float size, int weight) { return utf8::width(x.text.inter(weight, size), s); }

// =================================================================================================== the singers
namespace {
// skin, shirt, hair and the hair's outline of the six, in a box of 52 x 62
struct Look {
  SkColor skin, shirt, hair;
  const char* cut;
};
const Look kLook[6] = {
    // a drawn person: skin, shirt, hair colour and hair shape
    {0xfff2c9a5, 0xffd9574a, 0xff5a2f1d, "M10 26C6 6 42 2 42 25C43 34 44 40 41 44C39 34 38 26 35 20C27 22 18 20 15 17C13 24 12 34 10 43C7 38 9 32 10 26Z"},  // colour: the drawn person, the same in every theme
    {0xffc98f63, 0xff7d8ae0, 0xff241a17, "M9 24C5 4 45 3 43 24C46 30 45 37 41 38C42 28 39 22 36 18C28 13 21 14 16 18C12 23 11 30 11 38C6 36 6 29 9 24Z"},  // colour: the drawn person, the same in every theme
    {0xff8a5637, 0xffe5a52f, 0xff17110f, "M12 21C3 20 6 5 16 7C20 0 34 0 37 7C47 6 49 20 40 21C38 14 31 13 26 13C20 13 14 14 12 21Z"},  // colour: the drawn person, the same in every theme
    {0xffefc7a0, 0xff3f9d86, 0xffa8662c, "M12 22C9 6 24 3 30 6C38 4 43 12 40 22C37 17 33 14 27 15C20 16 16 15 12 22Z"},  // colour: the drawn person, the same in every theme
    {0xffa56c46, 0xff4a6fb0, 0xff2b211c, "M13 20C12 8 21 6 26 6C32 6 41 8 39 20C37 14 32 12 26 12C20 12 15 14 13 20Z"},  // colour: the drawn person, the same in every theme
    {0xffe6b48c, 0xff6b6d73, 0xffc9c2b4, "M11 23L10 11L17 13L20 4L26 10L33 3L35 12L42 10L41 23C37 17 32 15 26 15C20 15 15 17 11 23Z"}};  // colour: the drawn person, the same in every theme

void face(SkCanvas* c, int i, const SkRect& r, bool singing) {
  const Look& k = kLook[i];
  c->save();
  c->translate(r.left(), r.top());
  c->scale(r.width() / 52, r.height() / 62);
  auto path = [&](const char* d, SkColor col) {
    if (auto p = SkParsePath::FromSVGString(d)) c->drawPath(*p, fill(col));
  };
  path("M4 62C5 50 14 47 26 47S47 50 48 62Z", k.shirt);
  path("M20 38h12v10c-2 5-10 5-12 0Z", k.skin);
  path("M20 41c4 4 8 4 12 0v4c-4 3-8 3-12 0Z", SkColorSetA(SK_ColorBLACK, 0x33));
  c->drawOval(SkRect::MakeXYWH(12.5f, 11, 27, 32), fill(k.skin));
  path(k.cut, k.hair);
  if (i == 4) path("M13 29C13 47 39 47 39 29C38 35 33 34 26 34S14 35 13 29Z", k.hair);
  const SkColor dark = 0xff1b1512;  // colour: eyes
  c->drawCircle(20.5f, 26, 1.5f, fill(dark));
  c->drawCircle(31.5f, 26, 1.5f, fill(dark));
  SkPaint brow = stroke(k.hair, 1.4f);
  brow.setStrokeCap(SkPaint::kRound_Cap);
  c->drawLine(17.5f, 22.3f, 22.5f, 22.3f, brow);
  c->drawLine(29.5f, 22.3f, 34.5f, 22.3f, brow);
  const SkColor lips = 0xff5c1a1c;  // colour: mouth
  c->drawOval(SkRect::MakeXYWH(22, singing ? 33 : 34.7f, 8, singing ? 6 : 2.6f), fill(lips));
  c->restore();
}
}  // namespace

namespace {
constexpr float kRobotW = 62, kApart = 19;  // the Robot's card, and the room with the line before it
// a small robot head: an effect, not a person
void robot(SkCanvas* c, const ui::Ctx& x, const SkRect& r, SkColor ink) {
  const float u = r.width() / 24, cx = r.centerX(), t = r.top();
  const SkPaint line = stroke(ink, 1.6f);
  c->drawLine(cx, t + 2 * u, cx, t + 6 * u, line);
  c->drawCircle(cx, t + 2 * u, 1.6f * u, fill(ink));
  c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(cx - 9 * u, t + 6 * u, cx + 9 * u, t + 21 * u), 4 * u, 4 * u), line);
  c->drawCircle(cx - 4 * u, t + 12 * u, 2 * u, fill(ink));
  c->drawCircle(cx + 4 * u, t + 12 * u, 2 * u, fill(ink));
  c->drawLine(cx - 4 * u, t + 17 * u, cx + 4 * u, t + 17 * u, line);
  c->drawLine(cx - 11 * u, t + 11 * u, cx - 11 * u, t + 16 * u, line);
  c->drawLine(cx + 11 * u, t + 11 * u, cx + 11 * u, t + 16 * u, line);
}
}  // namespace
// card 0 to 5: the singers; card 6: the Robot
SkRect Faces::card(int i) const {
  const int n = (int)vox::people().size();
  const float gap = 6, w = (bounds().width() - gap * (float)(n - 1) - kApart - kRobotW) / (float)n;
  if (i >= n) return SkRect::MakeXYWH(bounds().width() - kRobotW, 0, kRobotW, bounds().height());
  return SkRect::MakeXYWH((float)i * (w + gap), 0, w, bounds().height());
}
int Faces::at(SkPoint p) const {
  for (int i = 0; i <= (int)vox::people().size(); ++i)
    if (card(i).contains(p.x(), p.y())) return i;
  return -1;
}
Cursor Faces::cursorAt(SkPoint p, uint32_t) const { return at(p) >= 0 ? Cursor::Point : Cursor::None; }
void Faces::paint(SkCanvas* c, const ui::Ctx& x) {
  const auto& P = vox::people();
  const bool sounds = noteAt(M, M.beat) >= 0;
  auto frame = [&](const SkRect& r, bool on) {
    c->drawRRect(SkRRect::MakeRectXY(r, x.th.radius, x.th.radius), fill(on ? ui::mix(x.th.accent, x.th.panel, .4f) : x.th.panel2));
    if (on) c->drawRRect(SkRRect::MakeRectXY(r.makeInset(.5f, .5f), x.th.radius, x.th.radius), stroke(x.th.accent, 1));
  };
  auto about = [&](const std::string& t, const SkRect& r, float top, bool on) {
    TextStyle st;
    st.size = x.th.fs1;
    st.color = on ? x.th.ink : x.th.mut;
    st.align = 1;
    st.maxLines = 2;
    auto para = x.text.layout(t, st, r.width() - 6);
    para->layout(r.width() - 6);
    para->paint(c, r.left() + 3, top);
  };
  // the face gives way when the card is low (the download's offer stands under the cards)
  auto faceW = [&](const SkRect& r) { return std::min({44.f, r.width() - 12, std::max(20.f, (r.height() - 52) * 52 / 62)}); };
  for (int i = 0; i < (int)P.size(); ++i) {
    const SkRect r = card(i);
    const bool on = !M.robot && M.person == P[(size_t)i].id;
    frame(r, on);
    const float fw = faceW(r), fh = fw * 62 / 52;
    face(c, i, SkRect::MakeXYWH(r.centerX() - fw / 2, r.top() + 5, fw, fh), on && sounds);
    say(c, x, P[(size_t)i].name, r.centerX(), r.top() + fh + 19, x.th.fs3, x.th.ink, 600, 1);
    about(P[(size_t)i].about, r, r.top() + fh + 23, on);
  }
  const SkRect r = card((int)P.size());
  c->drawLine(r.left() - kApart / 2, r.top() + 4, r.left() - kApart / 2, r.bottom() - 4, stroke(x.th.line, 1));
  frame(r, M.robot);
  const float fw = faceW(r), fh = fw * 62 / 52;
  robot(c, x, SkRect::MakeXYWH(r.centerX() - fw / 2, r.top() + 5 + (fh - fw) / 2, fw, fw), M.robot ? x.th.ink : x.th.mut);
  say(c, x, "Robot", r.centerX(), r.top() + fh + 19, x.th.fs3, x.th.ink, 600, 1);
  about("Effect", r, r.top() + fh + 23, M.robot);
}
bool Faces::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind != PointerEvent::Down || e.button != 0) return e.kind != PointerEvent::Down;
  const int i = at(p);
  if (i < 0) return false;
  if (i < (int)vox::people().size()) { if (onPick) onPick(vox::people()[(size_t)i].id); }
  else if (onRobot) onRobot();
  return true;
}
bool Faces::key(const KeyEvent& e) {
  if (!e.down || (e.key != Key::Left && e.key != Key::Right)) return false;
  const auto& P = vox::people();
  const int n = (int)P.size();
  int i = 0;
  for (int k = 0; k < n; ++k)
    if (M.person == P[(size_t)k].id) i = k;
  if (M.robot) i = n;
  i = std::clamp(i + (e.key == Key::Right ? 1 : -1), 0, n);
  if (i < n) { if (onPick) onPick(P[(size_t)i].id); }
  else if (onRobot) onRobot();
  return true;
}

// =================================================================================================== the words
namespace {
constexpr float kLineH = 24, kWordGap = 6, kPadW = 4, kSep = 7, kTakeW = 52;
}  // namespace

SkColor rhymeTint(int group) {
  // colour: rhymes share one of six colours, readable on the dark and the light panel
  static const SkColor kT[6] = {0xffffb35c, 0xff6cc8ff, 0xffc79bff, 0xff8fdc8a, 0xffff8fa8, 0xffe8dc6a};  // colour: the six rhyme colours
  return kT[group % 6];
}

void Chips::changed() {
  fLines = vox::linesOf(M.text, &M.said);
  fGroups = vox::rhymeGroups(fLines, &M.said);
  if (fSelLine >= (int)fLines.size()) fSelLine = fSelWord = -1;
  fRhymes.clear();
  if (fSelLine >= 0) {
    for (const vox::Syllable& s : fLines[(size_t)fSelLine])
      if (s.wi == fSelWord) {
        fRhymes = vox::rhymesOf(s.word, 10, &M.said);
        break;
      }
  }
  fLaid = false;
  invalidate();
}

void Chips::lay(const ui::Ctx& x) {
  if (fLaid) return;
  fLaid = true;
  fHits.clear();
  const float W = bounds().width(), size = x.th.fs3;
  float y = 0;
  for (int li = 0; li < (int)fLines.size(); ++li) {
    const vox::Line& S = fLines[(size_t)li];
    float cx = 0;
    const float right = W - kTakeW - 8;
    for (size_t k = 0; k < S.size();) {
      const int wi = S[k].wi;
      float w = 2 * kPadW;
      size_t e = k;
      for (; e < S.size() && S[e].wi == wi; ++e) w += saidWidth(x, S[e].text.empty() ? "\xC2\xB7" : S[e].text, size) + (e > k ? kSep : 0);
      if (cx > 0 && cx + w > right) cx = 0, y += kLineH;  // a long line goes on below
      fHits.push_back({SkRect::MakeXYWH(cx, y + 2, w, kLineH - 4), li, wi, -1, false});
      cx += w + kWordGap;
      k = e;
    }
    fHits.push_back({SkRect::MakeXYWH(W - kTakeW, y + 2, kTakeW, kLineH - 4), li, -1, -1, true});
    y += kLineH;
  }
  if (fSelLine >= 0) {  // the rhymes of the picked word
    y += 4;
    y += 18;
    float cx = 0;
    for (int i = 0; i < (int)fRhymes.size(); ++i) {
      const float w = saidWidth(x, fRhymes[(size_t)i], x.th.fs2) + 14;
      if (cx > 0 && cx + w > W) cx = 0, y += kLineH;
      fHits.push_back({SkRect::MakeXYWH(cx, y + 2, w, kLineH - 4), -1, -1, i, false});
      cx += w + 4;
    }
    y += kLineH;
  }
  fTall = y;
  fScroll = std::clamp(fScroll, 0.f, std::max(0.f, fTall - bounds().height()));
}

void Chips::paint(SkCanvas* c, const ui::Ctx& x) {
  lay(x);
  const float size = x.th.fs3;
  if (fLines.empty()) {
    say(c, x, "Each syllable shows here", 0, 16, x.th.fs2, x.th.mut);
    return;
  }
  const int at = noteAt(M, M.beat);
  c->save();
  c->clipRect(bounds());
  c->translate(0, -fScroll);
  float rhymeTop = -1;
  for (const Hit& h : fHits) {
    if (h.rhyme >= 0) {
      if (rhymeTop < 0) rhymeTop = h.r.top();
      c->drawRRect(SkRRect::MakeRectXY(h.r, x.th.radius, x.th.radius), fill(x.th.panel2));
      say(c, x, fRhymes[(size_t)h.rhyme], h.r.centerX(), h.r.centerY() + 4, x.th.fs2, x.th.ink, 400, 1);
      continue;
    }
    if (h.take) {
      const int take = h.line < (int)M.takes.size() ? M.takes[(size_t)h.line] : 0;
      c->drawRRect(SkRRect::MakeRectXY(h.r.makeInset(.5f, .5f), x.th.radius, x.th.radius), stroke(x.th.line, 1));
      say(c, x, "Take " + std::to_string(take + 1), h.r.centerX(), h.r.centerY() + 4, x.th.fs1, x.th.lab, 400, 1);
      continue;
    }
    const vox::Line& S = fLines[(size_t)h.line];
    const bool picked = h.line == fSelLine && h.word == fSelWord;
    c->drawRRect(SkRRect::MakeRectXY(h.r, x.th.radius, x.th.radius), fill(x.th.panel2));
    if (picked) c->drawRRect(SkRRect::MakeRectXY(h.r.makeInset(.5f, .5f), x.th.radius, x.th.radius), stroke(x.th.accent, 1));
    int group = -1;
    if (h.line < (int)fGroups.size() && h.word < (int)fGroups[(size_t)h.line].size()) group = fGroups[(size_t)h.line][(size_t)h.word];
    float cx = h.r.left() + kPadW;
    bool first = true;
    for (const vox::Syllable& s : S) {
      if (s.wi != h.word) continue;
      if (!first) c->drawLine(cx - kSep / 2, h.r.top() + 4, cx - kSep / 2, h.r.bottom() - 4, stroke(ui::withAlpha(x.th.ink, .25f), 1));
      const std::string t = s.text.empty() ? "\xC2\xB7" : s.text;
      // karaoke: the syllable that sounds is lit
      const bool lit = at >= 0 && M.notes[(size_t)at].line == h.line && M.notes[(size_t)at].wi == h.word && M.notes[(size_t)at].text == s.text;
      const float w = saidWidth(x, t, size);
      if (lit) c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(cx - 2, h.r.top() + 1, w + 4, h.r.height() - 2), 3, 3), fill(x.th.accent));
      say(c, x, t, cx, h.r.centerY() + 4.5f, size, lit ? x.th.onAccent : group >= 0 ? rhymeTint(group) : x.th.ink);
      cx += w + kSep;
      first = false;
    }
  }
  if (fSelLine >= 0) {
    std::string word;
    for (const vox::Syllable& s : fLines[(size_t)fSelLine])
      if (s.wi == fSelWord) word = s.word;
    float y = (rhymeTop >= 0 ? rhymeTop : fTall - kLineH + 2) - 8;
    say(c, x, fRhymes.empty() ? "No rhyme for " + word : "Rhymes with " + word, 0, y, x.th.fs1, x.th.mut);
  }
  c->restore();
  if (fTall > bounds().height()) {
    const float h = bounds().height(), th = std::max(12.f, h * h / fTall);
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(bounds().width() - 3, fScroll / (fTall - h) * (h - th), 3, th), 1.5f, 1.5f), fill(x.th.line));
  }
}

bool Chips::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind != PointerEvent::Down || e.button != 0) return e.kind != PointerEvent::Down;
  p.fY += fScroll;
  for (const Hit& h : fHits) {
    if (!h.r.contains(p.x(), p.y())) continue;
    if (h.take) {
      if (onTake) onTake(h.line);
    } else if (h.rhyme >= 0) {
      const std::string to = fRhymes[(size_t)h.rhyme];
      if (onSwap) onSwap(fSelLine, fSelWord, to);
    } else {
      const bool same = h.line == fSelLine && h.word == fSelWord;
      fSelLine = same ? -1 : h.line;
      fSelWord = same ? -1 : h.word;
      changed();
    }
    return true;
  }
  return false;
}
bool Chips::scroll(const ScrollEvent& e, SkPoint) {
  const float most = std::max(0.f, fTall - bounds().height());
  if (most <= 0) return false;
  const float to = std::clamp(fScroll - e.dy, 0.f, most);
  if (to != fScroll) fScroll = to, invalidate();
  return true;
}
SkRect Chips::wordRect(int line, int word) const {
  for (const Hit& h : fHits)
    if (h.line == line && h.word == word && !h.take) return h.r.makeOffset(0, -fScroll);
  return SkRect::MakeEmpty();
}
SkRect Chips::takeRect(int line) const {
  for (const Hit& h : fHits)
    if (h.line == line && h.take) return h.r.makeOffset(0, -fScroll);
  return SkRect::MakeEmpty();
}
SkRect Chips::rhymeRect(int i) const {
  for (const Hit& h : fHits)
    if (h.rhyme == i) return h.r.makeOffset(0, -fScroll);
  return SkRect::MakeEmpty();
}

// =================================================================================================== the ideas
namespace {
constexpr float kCardH = 50, kCardGap = 6;
SkColor ghostInk() { return 0xffffb35c; }  // colour: an idea's notes, the orange of the sung line
}  // namespace

void Ideas::set(std::vector<Idea> ideas, bool chords) {
  fIdeas = std::move(ideas);
  fChords = chords;
  invalidate();
}
SkRect Ideas::card(int i) const { return SkRect::MakeXYWH(0, (float)i * (kCardH + kCardGap), bounds().width(), kCardH); }
SkRect Ideas::againRect() const { return SkRect::MakeXYWH(0, 3 * (kCardH + kCardGap), bounds().width(), 22); }
int Ideas::at(SkPoint p) const {
  for (int i = 0; i < (int)fIdeas.size(); ++i)
    if (card(i).contains(p.x(), p.y())) return i;
  return -1;
}
Cursor Ideas::cursorAt(SkPoint p, uint32_t) const { return at(p) >= 0 || againRect().contains(p.x(), p.y()) ? Cursor::Point : Cursor::None; }
void Ideas::paint(SkCanvas* c, const ui::Ctx& x) {
  for (int i = 0; i < (int)fIdeas.size(); ++i) {
    const Idea& d = fIdeas[(size_t)i];
    const SkRect r = card(i);
    const SkColor ground = d.used ? ui::mix(x.th.accent, x.th.panel2, .4f) : x.th.panel2;
    c->drawRRect(SkRRect::MakeRectXY(r, x.th.radius, x.th.radius), fill(i == fHot ? ui::mix(x.th.ink, ground, .1f) : ground));
    // lit: the melody as it is; framed in the preview's colour: the one that shows over the grid
    if (d.used || i == fHot) c->drawRRect(SkRRect::MakeRectXY(r.makeInset(.5f, .5f), x.th.radius, x.th.radius), stroke(d.used ? x.th.accent : SkColorSetA(ghostInk(), 0xff), 1));
    say(c, x, d.name, r.left() + 8, r.top() + 15, x.th.fs2, x.th.ink, 600);
    say(c, x, d.about, r.left() + 8, r.top() + 29, x.th.fs1, x.th.mut);
    if (d.of) say(c, x, std::to_string(d.on) + " of " + std::to_string(d.of) + (fChords ? " main notes on chord" : " main notes in key"), r.left() + 8, r.top() + 43, x.th.fs1, x.th.mut);
    if (d.notes.empty()) continue;
    // a small picture of its notes at the right of the name
    double lo = 200, hi = 0, end = 0;
    for (const vox::Sung& n : d.notes) lo = std::min(lo, n.m), hi = std::max(hi, n.m), end = std::max(end, n.b + n.l);
    const SkRect pic = SkRect::MakeLTRB(r.right() - 62, r.top() + 6, r.right() - 8, r.top() + 24);
    for (const vox::Sung& n : d.notes) {
      const float nx = pic.left() + (float)(n.b / end) * pic.width(), ny = pic.bottom() - 2 - (float)((n.m - lo) / std::max(1.0, hi - lo)) * (pic.height() - 4);
      c->drawRect(SkRect::MakeXYWH(nx, ny, std::max(1.5f, (float)(n.l / end) * pic.width() - 1), 2), fill(ghostInk()));
    }
  }
  const SkRect a = againRect();
  c->drawRRect(SkRRect::MakeRectXY(a.makeInset(.5f, .5f), x.th.radius, x.th.radius), stroke(x.th.line, 1));
  say(c, x, "New idea", a.centerX(), a.centerY() + 4, x.th.fs2, x.th.ink, 400, 1);
}
bool Ideas::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind == PointerEvent::Move || e.kind == PointerEvent::Leave) {
    const int i = e.kind == PointerEvent::Leave ? -1 : at(p);
    if (i != fHot) {
      fHot = i;
      invalidate();
      if (onHover) onHover(i);
    }
    return false;
  }
  if (e.kind != PointerEvent::Down || e.button != 0) return true;
  if (const int i = at(p); i >= 0) {
    if (onPick) onPick(i);
    return true;
  }
  if (againRect().contains(p.x(), p.y())) {
    if (onAgain) onAgain();
    return true;
  }
  return false;
}
void Ideas::hoverChanged() {
  if (!hovered() && fHot >= 0) {
    fHot = -1;
    if (onHover) onHover(-1);
  }
  invalidate();
}

// =================================================================================================== the stage
const char* singerName(const std::string& k) {
  return k == "lead" ? "Lead" : k == "dbl" ? "Double" : k == "up" ? "Higher" : k == "dn" ? "Lower" : k == "oct" ? "Octave" : k == "spot" ? "Rhymes" : "Ad-lib";
}
std::vector<std::string> singerNames(const std::vector<Singer>& crew) {
  std::vector<std::string> o;
  for (size_t i = 0; i < crew.size(); ++i) {
    const auto n = 1 + std::count_if(crew.begin(), crew.begin() + (std::ptrdiff_t)i, [&](const Singer& q) { return q.kind == crew[i].kind; });
    o.push_back(singerName(crew[i].kind) + (n > 1 ? " " + std::to_string(n) : std::string()));
  }
  return o;
}
SkColor singerColor(const ui::Theme& t, const std::string& k) {
  if (k == "lead") return t.accent;
  if (k == "dbl") return 0xff7f97bd;                  // colour: a double, grey-blue
  if (k == "up" || k == "dn") return 0xffc99bff;      // colour: a harmony, violet
  if (k == "oct") return 0xff8fdc8a;                  // colour: the octave, green
  return 0xffffb35c;                                  // colour: rhymes and ad-libs, orange
}
void micIcon(SkCanvas* c, const SkRect& r, SkColor col) {
  const float u = r.width() / 12, cx = r.centerX();
  c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(cx - 2 * u, r.top() + .5f * u, cx + 2 * u, r.top() + 7 * u), 2 * u, 2 * u), fill(col));
  SkPaint p = stroke(col, 1.2f * u);
  p.setStrokeCap(SkPaint::kRound_Cap);
  c->drawArc(SkRect::MakeLTRB(cx - 3.8f * u, r.top() + 1.4f * u, cx + 3.8f * u, r.top() + 9 * u), 0, 180, false, p);
  c->drawLine(cx, r.top() + 9 * u, cx, r.top() + 11.2f * u, p);
}

SkPoint Stage::place(const Singer& s) const {
  const float w = bounds().width(), h = bounds().height();
  const fm::vocals::Heard q = fm::vocals::heardAt(s.x, s.y, M.width, M.back);  // where it is heard: Width and Distance move them all
  return {w * (.5f + (float)q.x * .44f), h * (.78f - (float)q.y * .62f)};
}
void Stage::redraw(const Singer& s) {
  const SkPoint q = place(s);
  invalidate(SkRect::MakeLTRB(q.x() - 15, q.y() - 15, q.x() + 15, q.y() + 15));
  rename();
}
namespace {
float ballR(const Singer& s) { return s.kind == "lead" ? 11 : 8.5f; }
}  // namespace
std::vector<Stage::Name> Stage::names(const ui::Ctx& x) const {
  const std::vector<std::string> say_ = singerNames(M.crew);
  const float size = x.th.fs1, h = bounds().height(), up = size, down = size * .3f;
  std::vector<Name> o(M.crew.size());
  std::vector<SkRect> taken{SkRect::MakeLTRB(0, h - 8 - up, 10 + saidWidth(x, "Left", size), h), SkRect::MakeLTRB(bounds().width() - 10 - saidWidth(x, "Right", size), h - 8 - up, bounds().width(), h)};
  for (const Singer& s : M.crew) {
    const SkPoint q = place(s);
    const float r = ballR(s);
    taken.push_back(SkRect::MakeLTRB(q.x() - r, q.y() - r, q.x() + r, q.y() + r));
  }
  std::vector<size_t> order(M.crew.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  auto first = [&](size_t i) { const Singer& s = M.crew[i]; return s.id == fDrag ? 0 : s.id == fHot ? 1 : s.id == fPick ? 2 : s.kind == "lead" ? 3 : 4; };
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return first(a) < first(b); });
  for (const size_t i : order) {
    const SkPoint q = place(M.crew[i]);
    const float r = ballR(M.crew[i]), w = saidWidth(x, say_[i], size);
    o[i].text = say_[i];
    auto at = [&](float left, float base) { return SkRect::MakeLTRB(left, base - up, left + w, base + down); };
    for (const SkRect& t : {at(q.x() - w / 2, q.y() + r + 12), at(q.x() - w / 2, q.y() - r - 5), at(q.x() + r + 5, q.y() + 4), at(q.x() - r - 5 - w, q.y() + 4)}) {
      if (!bounds().contains(t) || std::any_of(taken.begin(), taken.end(), [&](const SkRect& z) { return SkRect::Intersects(z, t); })) continue;
      o[i].r = t;
      taken.push_back(t);
      break;
    }
  }
  return o;
}
void Stage::rename() {
  if (!window()) return;
  std::vector<Name> now_ = names({window()->theme(), window()->text(), now()});
  if (now_.size() != fNames.size()) { fNames = std::move(now_); invalidate(); return; }
  for (size_t i = 0; i < now_.size(); ++i)
    if (now_[i].r != fNames[i].r || now_[i].text != fNames[i].text) invalidate(fNames[i].r.makeOutset(2, 2)), invalidate(now_[i].r.makeOutset(2, 2));
  fNames = std::move(now_);
}
void Stage::hoverChanged() {
  if (!hovered() && fHot >= 0) fHot = -1, rename();
}
int Stage::at(SkPoint p) const {
  for (int i = (int)M.crew.size() - 1; i >= 0; --i) {
    const SkPoint q = place(M.crew[(size_t)i]);
    if (std::hypot(p.x() - q.x(), p.y() - q.y()) <= 13) return M.crew[(size_t)i].id;
  }
  return -1;
}
Cursor Stage::cursorAt(SkPoint p, uint32_t) const { return fDrag >= 0 ? Cursor::Grabbing : at(p) >= 0 ? Cursor::Grab : Cursor::None; }
void Stage::paint(SkCanvas* c, const ui::Ctx& x) {
  const SkRect b = bounds();
  c->drawRRect(SkRRect::MakeRectXY(b, x.th.radius, x.th.radius), fill(x.th.display));
  c->save();
  c->clipRect(b);
  const SkPaint arc = stroke(x.th.line, 1);
  c->drawOval(SkRect::MakeXYWH(b.width() * .0f, b.height() * .08f, b.width(), b.height() * 2), arc);
  c->drawOval(SkRect::MakeXYWH(b.width() * .15f, b.height() * .4f, b.width() * .7f, b.height() * 1.6f), arc);
  say(c, x, "Left", 8, b.height() - 8, x.th.fs1, x.th.mut);
  say(c, x, "Right", b.width() - 8, b.height() - 8, x.th.fs1, x.th.mut, 400, 2);
  for (const Singer& s : M.crew) {
    const SkPoint q = place(s);
    const float r = ballR(s);
    SkColor col = singerColor(x.th, s.kind);
    if (s.off) col = ui::mix(col, x.th.display, .35f);
    c->drawCircle(q.x(), q.y(), r, fill(col));
    if (s.id == fPick && focused()) c->drawCircle(q.x(), q.y(), r + 2.5f, stroke(x.th.ink, 1));
  }
  fNames = names(x);
  for (const Name& n : fNames)
    if (!n.r.isEmpty()) say(c, x, n.text, n.r.left(), n.r.bottom() - x.th.fs1 * .3f, x.th.fs1, x.th.lab);
  c->restore();
}
bool Stage::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind == PointerEvent::Move && fDrag < 0)
    if (const int h = at(p); h != fHot) fHot = h, rename();
  if (e.kind == PointerEvent::Down && e.button == 0) {
    const int id = at(p);
    fPick = id;
    invalidate();
    if (id < 0) return false;
    focus();
    if (e.clicks >= 2) {
      for (const Singer& s : M.crew)
        if (s.id == id && s.kind != "lead" && onRemove) onRemove(id);
      return true;
    }
    fDrag = id;
    return true;
  }
  if (e.kind == PointerEvent::Move && fDrag >= 0) {
    const float w = bounds().width(), h = bounds().height();
    for (const Singer& s : M.crew) {
      if (s.id != fDrag) continue;
      const fm::vocals::Heard to{std::clamp((p.x() / w - .5f) / .44f, -1.f, 1.f), std::clamp((.78f - p.y() / h) / .62f, 0.f, 1.f)};
      fm::vocals::Heard v = fm::vocals::writtenAt(to, {s.x, s.y}, M.width, M.back);
      if (s.kind == "lead" && std::fabs(v.x) < .05) v.x = 0;  // the lead finds the middle by itself
      if (onMove && (v.x != s.x || v.y != s.y)) onMove(fDrag, v.x, v.y);
      break;
    }
    return true;
  }
  if (e.kind == PointerEvent::Up && fDrag >= 0) {
    fDrag = -1;
    rename();
    if (onDone) onDone();
    return true;
  }
  return false;
}
bool Stage::key(const KeyEvent& e) {
  if (!e.down) return false;
  for (const Singer& s : M.crew) {
    if (s.id != fPick) continue;
    if ((e.key == Key::Delete || e.key == Key::Backspace) && s.kind != "lead") {
      if (onRemove) onRemove(s.id);
      return true;
    }
    const double dx = e.key == Key::Left ? -.05 : e.key == Key::Right ? .05 : 0, dy = e.key == Key::Up ? .05 : e.key == Key::Down ? -.05 : 0;
    if ((dx || dy) && onMove) {
      onMove(s.id, std::clamp(s.x + dx, -1.0, 1.0), std::clamp(s.y + dy, 0.0, 1.0));
      if (onDone) onDone();
      return true;
    }
  }
  return false;
}

}  // namespace fn::vocal
