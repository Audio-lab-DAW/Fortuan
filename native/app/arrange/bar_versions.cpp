// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The versions of the bar's read-outs (Ilja, 30 Dec 2026: every button has a few clean versions with other information, one
// click away in its right-click menu). Ilja's picks come first: LP 3 with LE 2 (the song once, the loop lit in it, a flag at
// each end), VB 3 (bar, beat and the song part), VE 2 (four lights under the tempo) and VL 2 (LUFS with its target).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/arrange.h"
#include "arrange/bar_buttons.h"
#include "arrange/bar_parts.h"
#include "arrange/draw_util.h"
#include "arrange/live_row.h"
#include "arrange/loop_hand.h"
#include "arrange/loudness.h"
#include "arrange/section_name.h"
#include "core/safe_text.h"
#include "include/core/SkPathBuilder.h"

namespace fn::ui {

namespace {
struct Inks { SkColor ink, lab, off, amber; };
Inks inks(const Theme& th) {
  if (th.flat) return {th.ink, th.lab, mix(th.ink, th.well, 0.18f), th.warn};
  return {pageC(0xffcfe6ff), pageC(0xffa9bdd6), pageC(0xff3a3d48), pageC(0xfff5a742)};
}

// where the song's picture ends: its last bar, its last part, or the loop if that goes on longer
double songEnd(const song::Song& S, double least = 0) {
  double e = std::max({S.sigs.barEnd(S.endBeat), least, 4.0});
  for (auto& s : S.sections) if (!s.side) e = std::max(e, s.start + s.len);
  return e;
}

const song::Section* partAt(const song::Song& S, double beat) {
  for (auto& s : S.sections) if (!s.side && beat >= s.start - 1e-6 && beat < s.start + s.len - 1e-6) return &s;
  return nullptr;
}

// the song in a line, every part as long as it is and in its colour; share = how strong, plain = where no part lies
std::vector<ArrClock::Piece> piecesOf(const song::Song& S, double end) {
  std::vector<ArrClock::Piece> v;
  for (auto& s : S.sections) if (!s.side) v.push_back({float(s.start / end), float((s.start + s.len) / end), s.color});
  return v;
}
void songLine(SkCanvas* c, const Theme& th, const std::vector<ArrClock::Piece>& parts, const SkRect& r, float share, SkColor plain) {
  const SkColor ground = th.flat ? th.well : pageC(0xff14161c);
  c->drawRect(r, fillP(mix(plain, ground, share * 0.6f)));
  for (auto& s : parts) {
    const float a = r.left() + s.a * r.width(), z = std::max(a + 1, r.left() + s.b * r.width() - 1);
    c->drawRect(SkRect::MakeLTRB(a, r.top(), std::min(z + 1, r.right()), r.bottom()), fillP(ground));
    c->drawRect(SkRect::MakeLTRB(a, r.top(), z, r.bottom()), fillP(mix(s.col, ground, share)));
  }
}

// a part's name in its room, shortened as over the song: Verse 2 = Vrs 2, never one letter alone
std::string partName(const SkFont& f, const std::string& s, float room) {
  return sectionShort(s, [&](const std::string& q) { return utf8::width(f, q); }, room);
}

std::string shortTime(double s) {
  s = std::max(0.0, s);
  const int tenth = int(s * 10 + 1e-6);
  char t[32];
  std::snprintf(t, sizeof t, "%d:%02d.%d", tenth / 600, tenth / 10 % 60, tenth % 10);
  return t;
}
}  // namespace

// ============================================================================================ the loop in the song

void LocatorLcd::setBoth(bool on) {
  if (fBoth == on) return;
  fBoth = on;
  outset = on ? 1 : 3;
  themeChanged();
  invalidate();
}

SkRect LocatorLcd::songRect() const { return SkRect::MakeLTRB(4, bounds().bottom() - 10, bounds().right() - 4, bounds().bottom() - 3); }

double LocatorLcd::span() const {
  const song::Song* S = fS->song();
  if (!S) return 4;
  return songEnd(*S, fGrab ? fEnd0 : loopSpan(fS, 0, 1).b);  // it keeps its length while an end is in the hand
}

SkPoint LocatorLcd::flagAt(bool end) const {
  const LoopSpan L = loopSpan(fS, 0, 1);
  const SkRect r = songRect();
  const double all = span(), b = end ? (L.has ? L.b : all) : (L.has ? L.a : 0);
  return {r.left() + float(std::clamp(b / all, 0.0, 1.0)) * r.width(), r.centerY()};
}

void LocatorLcd::paintBoth(SkCanvas* c, const Ctx& x) {
  const SkRect b = bounds(), r = songRect();
  const Theme& th = x.th;
  drawLcd(c, b, 6);
  song::Song* S = fS->song();
  if (!S) return;
  const Inks k = inks(th);
  const LoopSpan L = loopSpan(fS, 0, 1);
  const double all = span(), from = L.has ? L.a : 0, to = L.has ? L.b : all;
  const float x1 = flagAt(false).x(), x2 = std::max(x1 + 2, flagAt(true).x());
  // the whole song faint, the loop's piece of it in full colour
  const std::vector<ArrClock::Piece> parts = piecesOf(*S, all);
  songLine(c, th, parts, r, 0.3f, k.lab);
  c->save();
  c->clipRect(SkRect::MakeLTRB(x1, r.top(), x2, r.bottom()));
  songLine(c, th, parts, r, L.on ? 1.f : 0.6f, L.on ? loopHi(true) : k.lab);
  c->restore();
  // a flag at each end, pointing into the loop
  const SkColor flag = L.on ? (th.flat ? th.ink : SK_ColorWHITE) : k.lab;
  for (int e = 0; e < 2; ++e) {
    const float fx = e ? x2 : x1, d = e ? -1.f : 1.f, big = fHot == e + 1 ? 1.25f : 1.f;
    c->drawRect(SkRect::MakeLTRB(e ? fx - 1.5f : fx, r.top() - 4, e ? fx : fx + 1.5f, r.bottom() + 1), fillP(flag));
    SkPathBuilder p;
    p.moveTo(fx, r.top() - 5);
    p.lineTo(fx + d * 6 * big, r.top() - 5 + 2.6f * big);
    p.lineTo(fx, r.top() - 5 + 5.2f * big);
    p.close();
    c->drawPath(p.detach(), fillP(flag));
  }
  // over them: the part and the bar each end is in, as near to its flag as both have room
  struct Say { std::string name, bar; SkColor col = 0; float nw = 0, w = 0; } say[2];
  const SkFont f = x.text.inter(600, 9.5f);
  for (int e = 0; e < 2; ++e) {
    const double at = e ? to : from;
    if (const song::Section* s = partAt(*S, e ? at - 1e-3 : at)) { say[e].name = s->name; say[e].col = s->color; }
    const song::SigMap::Pos p = S->sigs.pos(at + 1e-6);
    say[e].bar = p.in > 0.01 ? S->sigs.barBeat(at + 1e-6) : std::to_string(p.bar + 1);
    const float bw = utf8::digitsWidth(f, say[e].bar), room = (r.width() - 10) / 2 - bw - 4;
    say[e].name = partName(f, say[e].name, room);
    say[e].nw = say[e].name.empty() ? 0 : utf8::width(f, say[e].name) + 4;
    say[e].w = say[e].nw + bw;
  }
  float l = x1, q = x2 - say[1].w;
  if (q < l + say[0].w + 8) {
    const float mid = (l + q + say[0].w) / 2;
    l = mid - say[0].w - 4;
    q = mid + 4;
  }
  l = std::max(r.left(), l);
  q = std::max(q, l + say[0].w + 8);
  if (q + say[1].w > r.right()) {
    q = r.right() - say[1].w;
    l = std::max(r.left(), std::min(l, q - say[0].w - 8));
  }
  for (int e = 0; e < 2; ++e) {
    const float at = std::round(e ? q : l);
    if (!say[e].name.empty()) utf8::draw(c, say[e].name, at, 12, f, fillP(say[e].col));
    utf8::drawDigits(c, say[e].bar, at + say[e].nw, 12, f, fillP(L.on ? k.ink : k.lab));
  }
}

int LocatorLcd::hitBoth(SkPoint p) const {
  const float a = std::fabs(p.x() - flagAt(false).x()), z = std::fabs(p.x() - flagAt(true).x());
  if (std::min(a, z) <= 7) return a < z || (a == z && p.x() < flagAt(false).x()) ? 1 : 2;
  return p.x() > flagAt(false).x() && p.x() < flagAt(true).x() ? 3 : 0;
}

Cursor LocatorLcd::cursorAt(SkPoint p, uint32_t) const {
  if (!fBoth) return cursor;
  const int h = fGrab ? fGrab : hitBoth(p);
  return h == 1 || h == 2 ? Cursor::SizeH : Cursor::Point;
}

// An end goes along with the pointer, to whole bars; up and down is the fine way, a bar every six points. The lit piece moves
// as a whole. A click on another part of the song loops that part.
bool LocatorLcd::pointerBoth(const PointerEvent& e, SkPoint p) {
  song::Song* S = fS->song();
  if (e.kind == PointerEvent::Leave || (e.kind == PointerEvent::Move && !fGrab)) {
    const int h = e.kind == PointerEvent::Leave ? 0 : hitBoth(p);
    if (h != fHot) { fHot = h; invalidate(); }
    return true;
  }
  const LoopSpan now = loopSpan(fS, 0, 1);
  if (e.kind == PointerEvent::Down) {
    fEnd0 = now.b;
    fA0 = now.has ? now.a : 0;
    fZ0 = now.has ? now.b : span();
    fDown = p;
    fMoved = false;
    fGrab = hitBoth(p);
    if (!fGrab) fGrab = 4;  // outside the loop: a click there
    fHot = fGrab;
    invalidate();
    return true;
  }
  if (e.kind == PointerEvent::Move && fGrab) {
    if (fGrab == 4 || !(window() && window()->captured() == this)) return true;
    if (!fMoved && std::hypot(p.x() - fDown.x(), p.y() - fDown.y()) < 3) return true;
    fMoved = true;
    const double bar = S->sigs.at(fGrab == 2 ? fZ0 : fA0).barLen();
    const double by = double(p.x() - fDown.x()) / songRect().width() * span() + std::round((fDown.y() - p.y()) / 6) * bar;
    double a = now.has ? now.a : fA0, z = now.has ? now.b : fZ0;
    if (fGrab == 1) a = std::clamp(S->sigs.nearestBar(fA0 + by), 0.0, std::max(0.0, fZ0 - bar));
    else if (fGrab == 2) z = std::max(fA0 + S->sigs.at(fA0).barLen(), S->sigs.nearestBar(fZ0 + by));
    else { a = std::max(0.0, S->sigs.nearestBar(std::max(0.0, fA0 + by))); z = a + (fZ0 - fA0); }
    if (!now.has || a != now.a || z != now.b) { fS->setLoopNow(now.on, a, z); invalidate(); }
    return true;
  }
  if (e.kind == PointerEvent::Up) {
    const int was = std::exchange(fGrab, 0);
    if (fMoved) fS->loopDone();
    else if (was == 4) {
      const double at = double(p.x() - songRect().left()) / songRect().width() * span();
      for (int i = 0; i < (int)S->sections.size(); ++i)
        if (const song::Section& s = S->sections[(size_t)i]; !s.side && at >= s.start && at < s.start + s.len && !fS->sectionLooped(i)) { fS->loopSection(i); break; }
    }
    fHot = hitBoth(p);
    invalidate();
    return true;
  }
  return false;
}

// ============================================================================================ the bar counter and its time

ArrClock::Bar ArrClock::barOf(const std::string& id) { return id == "all" ? Bar::All : id == "beat" ? Bar::Beat : id == "lights" ? Bar::Lights : id == "inpart" ? Bar::InPart : Bar::Part; }
ArrClock::Time ArrClock::timeOf(const std::string& id) { return id == "left" ? Time::Left : id == "both" ? Time::Both : id == "next" ? Time::Next : id == "song" ? Time::Song : Time::Played; }

// what the chosen version writes; true = something of it is new
bool ArrClock::reckon(double beat, const song::Song* S) {
  Said n;
  song::SigMap::Pos p;
  static const song::SigMap plain;
  const song::SigMap& sigs = S ? S->sigs : plain;
  p = sigs.pos(beat + 1e-6);
  const double unit = 4.0 / std::max(1, p.sig ? p.sig->d : 4);
  n.beats = std::max(1, (int)std::lround(p.len / unit));
  n.beat = std::clamp(int(p.in / unit), 0, n.beats - 1);
  const double end = S ? songEnd(*S) : 4;
  const int width = std::max(2, (int)std::to_string(sigs.pos(end).bar + 1).size());  // the beat stays in its place from bar 9 to bar 10
  char t[64];
  const song::Section* part = S ? partAt(*S, beat) : nullptr;
  std::snprintf(t, sizeof t, fBar == Bar::Lights || fBar == Bar::InPart ? "%*d" : "%*d. %d", width, p.bar + 1, n.beat + 1);
  n.bar = t;
  if (part) {
    n.name = part->name;
    n.col = part->color;
    if (fBar == Bar::InPart) {
      std::snprintf(t, sizeof t, "%*d", width, p.bar - sigs.pos(part->start + 1e-6).bar + 1);
      n.bar = t;
      n.of = "of " + std::to_string((int)std::lround(sigs.barsIn(part->start, part->start + part->len)));
      n.in = int(std::clamp((beat - part->start) / part->len, 0.0, 1.0) * 100);
    }
  }
  if (S && fTimeAs != Time::Played) {
    const double at = S->tempo.secOf(beat);
    n.played = shortTime(at);
    n.left = shortTime(S->tempo.secOf(end) - at);
    n.place = int(std::clamp(beat / end, 0.0, 1.0) * 200);
    if (fTimeAs == Time::Song) n.pieces = piecesOf(*S, end);
    if (fTimeAs == Time::Next) {
      const song::Section* next = nullptr;
      for (auto& s : S->sections) if (!s.side && s.start > beat + 1e-6 && (!next || s.start < next->start)) next = &s;
      const double to = next ? next->start : end;
      n.next = next ? next->name : "End";
      n.nextCol = next ? next->color : 0;
      const int bars = std::max(0, (int)std::ceil(sigs.barsIn(beat, to) - 1e-6)), secs = std::max(0, (int)std::ceil(S->tempo.secOf(to) - at));
      n.in2 = "in " + std::to_string(bars) + (bars == 1 ? " bar, " : " bars, ") + std::to_string(secs) + " s";
      n.played.clear();  // its tenths are not shown: nothing to draw for them
      n.left.clear();
      n.place = 0;
    }
  }
  if (n == fSaid) return false;
  fSaid = std::move(n);
  return true;
}

void ArrClock::setShows(const std::string& bar, const std::string& time) {
  fBar = barOf(bar);
  fTimeAs = timeOf(time);
  fSaid = {};
  fBars.clear();  // everything is written anew
  invalidate();
}

void ArrClock::paintBar(SkCanvas* c, const Ctx& x) const {
  const Inks k = inks(x.th);
  const float right = kW - 8;
  const SkFont num = x.text.inter(600, fBar == Bar::Beat ? 14 : 12.5f), small = x.text.inter(600, 9);
  utf8::drawDigits(c, fSaid.bar, kFrom, fBar == Bar::Beat ? kBarY + 0.5f : kBarY, num, fillP(k.ink));
  const float end = kFrom + utf8::digitsWidth(num, fSaid.bar);
  if (fBar == Bar::Part && !fSaid.name.empty()) {
    const SkFont f = x.text.inter(600, 10);
    const std::string n = partName(f, fSaid.name, right - end - 8);
    utf8::draw(c, n, right - utf8::width(f, n), kBarY - 0.5f, f, fillP(fSaid.col));
  } else if (fBar == Bar::Lights) {
    const float l = end + 9, gap = fSaid.beats > 8 ? 2 : 3, w = (right - l - gap * (fSaid.beats - 1)) / fSaid.beats;
    for (int i = 0; i < fSaid.beats; ++i) c->drawRect(SkRect::MakeXYWH(l + i * (w + gap), 6, w, 6), fillP(i != fSaid.beat ? k.off : i ? k.ink : k.amber));
  } else if (fBar == Bar::InPart && !fSaid.of.empty()) {
    utf8::draw(c, fSaid.of, end + 4, kBarY, small, fillP(k.lab));
    const float l = end + 4 + utf8::width(small, fSaid.of) + 6;
    c->drawRect(SkRect::MakeLTRB(l, 7, right, 11), fillP(k.off));
    if (fSaid.in > 0) c->drawRect(SkRect::MakeLTRB(l, 7, l + (right - l) * fSaid.in / 100, 11), fillP(fSaid.col));
  }
}

void ArrClock::paintTime(SkCanvas* c, const Ctx& x) const {
  const Inks k = inks(x.th);
  const float y = kTimeY, right = kW - 8;
  const SkFont f = x.text.inter(600, 9.5f), sign = x.text.inter(600, 8.5f);
  if (fTimeAs == Time::Left) {
    utf8::draw(c, "T\u2212", 7, y, sign, fillP(k.amber));
    utf8::drawDigits(c, fSaid.left, right - utf8::digitsWidth(f, fSaid.left), y, f, fillP(k.lab));
  } else if (fTimeAs == Time::Both) {
    utf8::drawDigits(c, fSaid.played, kFrom - 6, y, f, fillP(k.lab));
    const float l = right - utf8::digitsWidth(f, fSaid.left);
    utf8::drawDigits(c, fSaid.left, l, y, f, fillP(k.lab));
    utf8::draw(c, "T\u2212", l - 3 - utf8::width(sign, "T\u2212"), y, sign, fillP(k.amber));
  } else if (fTimeAs == Time::Next) {
    const float w = utf8::width(f, fSaid.in2);
    const std::string n = partName(f, fSaid.next, right - 7 - w - 5);
    utf8::draw(c, n, 7, y, f, fillP(fSaid.nextCol ? fSaid.nextCol : k.ink));
    utf8::draw(c, fSaid.in2, 7 + utf8::width(f, n) + 5, y, f, fillP(k.lab));
  } else if (fTimeAs == Time::Song) {
    const float from = dotted() ? 32 + kDotsW - 2 : kFrom - 6;
    utf8::drawDigits(c, fSaid.played, from, y, f, fillP(k.lab));
    const SkRect r = SkRect::MakeLTRB(from + utf8::digitsWidth(f, fSaid.played) + 6, 18.5f, right, 23);
    songLine(c, x.th, fSaid.pieces, r, 0.9f, k.lab);
    const float px = r.left() + r.width() * fSaid.place / 200.f;
    c->drawRect(SkRect::MakeLTRB(px - 0.75f, r.top() - 1.5f, px + 0.75f, r.bottom() + 1), fillP(x.th.flat ? x.th.ink : SK_ColorWHITE));
  }
}

// ============================================================================================ the tempo's beat lights

SkRect TempoLcd::lightsRect() const { return SkRect::MakeLTRB(kStepW + 1, bounds().bottom() - 7.5f, bounds().right() - kStepW - 1, bounds().bottom() - 4); }

void TempoLcd::setLights(bool on) { if (fLights != on) { fLights = on; invalidate(); } }

void TempoLcd::beatAt(int beat, int of) {
  if (beat == fBeat && of == fOf) return;
  fBeat = beat;
  fOf = std::max(1, of);
  if (fLights) invalidate(lightsRect());
}

void TempoLcd::paintLights(SkCanvas* c, const Ctx& x, float alpha) const {
  const Inks k = inks(x.th);
  const SkRect r = lightsRect();
  const float gap = fOf > 8 ? 1.5f : 2.5f, w = (r.width() - gap * (fOf - 1)) / fOf;
  for (int i = 0; i < fOf; ++i) c->drawRect(SkRect::MakeXYWH(r.left() + i * (w + gap), r.top() + 0.5f, w, 3), fillP(withAlpha(i != fBeat ? k.off : i ? k.ink : k.amber, alpha)));
}

// ============================================================================================ LUFS

void LoudButton::setShows(Shows s) { if (fShows != s) { fShows = s; invalidate(); } }

// under the number: how far it is from the target (the mark in the middle, six LU to each side), or the last eight seconds
void LoudButton::paintMore(SkCanvas* c, const Ctx& x, const SkRect& b, bool sounds, SkColor lamp) const {
  const Inks k = inks(x.th);
  const float l = b.left() + 5, r = b.right() - 5;
  if (fShows == Shows::Target) {
    const float y = b.bottom() - 4, mid = std::round((l + r) / 2);
    c->drawRect(SkRect::MakeLTRB(l, y, r, y + 2), fillP(withAlpha(k.ink, 0.25f)));
    c->drawRect(SkRect::MakeLTRB(mid - 0.5f, y - 1.5f, mid + 0.5f, y + 3.5f), fillP(k.ink));
    if (!sounds) return;
    const float at = std::clamp(mid + (fM.S - fM.target().lufs) / 6 * (r - l) / 2, l + 1.5f, r - 1.5f);
    c->drawRect(SkRect::MakeLTRB(at - 1.5f, y - 0.5f, at + 1.5f, y + 2.5f), fillP(lamp));
    return;
  }
  const int n = std::min(int(r - l), fM.count() / 2);
  const float top = b.top() + 3, foot = b.bottom(), want = fM.target().lufs;
  SkPaint p = fillP(withAlpha(lamp, 0.35f));
  p.setAntiAlias(false);
  for (int i = 0; i < n; ++i) {
    const float s = fM.at(i * 2, n * 2).s, h = std::clamp((s - want + 18) / 24, 0.f, 1.f) * (foot - top);
    if (h > 0) c->drawRect(SkRect::MakeXYWH(r - n + i, foot - h, 1, h), p);
  }
}

// ============================================================================================ the choice

void ArrangeScreen::versionsFirst(std::vector<MenuItem>& m, const std::vector<std::pair<const char*, const char*>>& rows, const std::vector<std::string>& only) {
  if (!prefPics) return;
  std::vector<MenuItem> top;
  for (auto& [id, name] : rows) {
    MenuItem h;
    h.label = name;
    h.head = true;
    top.push_back(std::move(h));
    top.push_back(prefPics(id, only));
  }
  if (!m.empty() && !m[0].head) top.push_back({"-"});
  m.insert(m.begin(), std::make_move_iterator(top.begin()), std::make_move_iterator(top.end()));
}

void ArrangeScreen::barShows(const std::string& id, const std::string& v) {
  if (id == "arrange.loopShows") {
    const bool both = v != "boxes";
    fLocL->setBoth(both);
    if (auto* b = static_cast<BottomBar*>(fTransport); b && fLoopFold < b->folds.size()) b->folds[fLoopFold].saves = both ? LocatorLcd::kBothW - LocatorLcd::kBothSmall : 0;
    fLocL->tip = both ? "Loop in the song. Drag a flag: loop start or end. Drag the lit piece: move the loop. Click a part: loop it. Right-click: song parts" : "Loop start, and its song part. Drag up or down: whole bars. Right-click: loop a part of the song";
    for (auto& k : fBarControls) {
      if (k.id == "transport.locatorLeft") { k.width = both ? LocatorLcd::kBothW : LocatorLcd::kFlatW; k.name = both ? "loop box" : "left locator"; k.tip = fLocL->tip; }
      if (k.id == "transport.locatorRight") k.gone = both;  // one box has both ends
    }
    applyControls();
    if (!pref) fLocR->setHidden(both);
  } else if (id == "arrange.barShows" || id == "arrange.timeShows") {
    (id == "arrange.barShows" ? fBarShows : fTimeShows) = v;
    fClock->setShows(fBarShows, fTimeShows);
    fClock->set(fBeat, fSong.get());
  } else if (id == "arrange.tempoShows") {
    static_cast<TempoLcd*>(fTempo)->setLights(v == "lights");
    fClock->setDots(v != "lights");
  } else if (id == "arrange.loudShows") {
    static_cast<LoudButton*>(fLoudBtn)->setShows(v == "number" ? LoudButton::Shows::Number : v == "history" ? LoudButton::Shows::History : LoudButton::Shows::Target);
    loud.history = v == "history";
  }
}

}  // namespace fn::ui
