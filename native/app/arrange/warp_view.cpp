// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the warp view shows and takes besides its markers (docs/native-ui/warp-kinds.md): each piece's kind and how
// far it is stretched, the hits at the clip's foot, the small button beside a picked marker, and the pitch line.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "arrange/warp_bar.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"

namespace fn::ui {
namespace {
constexpr float kHits = 13;    // the row of hits at the foot
constexpr float kTag = 14;     // the row of names under the band
constexpr float kBtn = 15;

double rateOf(const song::Song& S, const song::Clip& k, size_t i) {  // how much longer a piece is than it was recorded (1 = the same)
  const double og = k.start - k.off, ds = k.warp[i + 1].s - k.warp[i].s;
  return ds > 1e-6 ? S.tempo.span(og + k.warp[i].b, og + k.warp[i + 1].b) / ds : 1;
}
bool inView(const ArrangeScreen* s, const std::string& id) { return s->tool == ArrangeScreen::Tool::Warp && s->warpBar() && s->warpBar()->has(id); }
double snapSemis(const ArrangeScreen* s, double v, bool free) {
  if (free) return std::round(v * 20) / 20;  // 5 cents
  if (!s->pitchInKey || !s->keySteps) return std::round(v);
  const unsigned m = s->keySteps();
  if (!(m & 0xFFF)) return std::round(v);
  for (int d = 0; d < 12; ++d)
    for (int q : {(int)std::round(v) - (v < std::round(v) ? d : -d), (int)std::round(v) + (v < std::round(v) ? d : -d)}) if (m >> (((q % 12) + 12) % 12) & 1) return q;
  return std::round(v);
}
}  // namespace

// slower: yellow to red, faster: blue to violet, the further the stronger; 0 = as it was recorded
SkColor stretchTint(double rate) {
  const double a = std::log2(std::max(1e-3, rate));
  if (std::fabs(a) < .02) return 0;
  const float t = (float)std::min(1.0, std::fabs(a));
  const SkColor c = a > 0 ? mix(0xffff5a46, 0xffffd24a, t) : mix(0xffa868ff, 0xff4aa8ff, t);  // colour: tells slow from fast, the same in every theme
  return SkColorSetA(c, (U8CPU)(255 * std::min(1.f, .4f + t)));
}

std::vector<std::pair<SkRect, SkColor>> ArrTimeline::wavePieces(const song::Clip& k) const {  // in the wave picture's own points
  std::vector<std::pair<SkRect, SkColor>> r;
  if (!k.warpOn || k.warp.size() < 2 || !inView(fS, k.id)) return r;
  for (size_t i = 0; i + 1 < k.warp.size(); ++i) {
    const SkColor t = stretchTint(rateOf(*fS->song(), k, i));
    const float a = i ? float(k.warp[i].b - k.off) : -1e4f, z = i + 2 < k.warp.size() ? float(k.warp[i + 1].b - k.off) : 1e4f;
    if (!r.empty() && r.back().second == t) r.back().first.fRight = z;
    else r.push_back({SkRect::MakeLTRB(a, -1, z, 2), t});
  }
  if (r.size() == 1 && !r[0].second) r.clear();
  return r;
}

ArrTimeline::WarpRows ArrTimeline::warpRows(const song::Clip& k, const SkRect& r) const {
  WarpRows q;
  if (!k.warpOn || k.warp.size() < 2 || !inView(fS, k.id)) return q;
  q.top = bodyTop(r) - 1 + (r.height() > 30 ? 12 : 0);
  q.bottom = r.bottom() - 1;
  q.on = q.bottom - q.top > 60;
  if (!q.on) return q;
  q.tags = q.top + kTag;
  q.hits = q.bottom - kHits;
  return q;
}

float ArrTimeline::pitchY(const song::Clip& k, const WarpRows& q, double v) const {
  double top = 12;
  for (const auto& p : k.pitch) top = std::max(top, std::ceil(std::fabs(p.second) / 12) * 12);
  const float mid = (q.tags + q.hits) / 2, h = (q.hits - q.tags) / 2 - 5;
  return mid - (float)(std::clamp(v, -top, top) / top) * h;
}
double ArrTimeline::pitchV(const song::Clip& k, const WarpRows& q, float y) const {
  double top = 12;
  for (const auto& p : k.pitch) top = std::max(top, std::ceil(std::fabs(p.second) / 12) * 12);
  const float mid = (q.tags + q.hits) / 2, h = (q.hits - q.tags) / 2 - 5;
  if (y < q.tags || y > q.hits) top += 12;  // pulled out of the lane: an octave more
  return std::clamp((double)((mid - y) / h) * top, -48.0, 48.0);
}

// the hits by the sound's own ear, changed by hand; seconds of the recording
std::vector<ArrTimeline::HitMark> ArrTimeline::hitMarks(const song::Clip& k) const {
  std::vector<HitMark> r;
  if (const std::vector<double>* own = fS->clipHits ? fS->clipHits(k.buf) : nullptr)
    for (double s : *own) if (std::none_of(k.warpHow.cut.begin(), k.warpHow.cut.end(), [&](double x) { return std::fabs(x - s) < .03; })) r.push_back({s, false});
  for (double s : k.warpHow.add) r.push_back({s, true});
  std::sort(r.begin(), r.end(), [](const HitMark& a, const HitMark& b) { return a.s < b.s; });
  return r;
}

SkRect ArrTimeline::markerButton(const song::Clip& k, const WarpRows& q) const {
  if (!q.on || !fS->markerItems || fS->warpPicks.size() != 1 || fG != G::None) return SkRect::MakeEmpty();
  for (size_t i = 1; i + 1 < k.warp.size(); ++i)
    if (fS->warpPicked(k, k.warp[i].s)) return SkRect::MakeXYWH(xOf(k.start - k.off + k.warp[i].b) + 8, q.top + kTag + 2, kBtn + 3, kBtn);
  return SkRect::MakeEmpty();
}

void ArrTimeline::drawWarpMore(SkCanvas* c, const Ctx& x, const song::Clip& k, const SkRect& r) {
  const WarpRows q = warpRows(k, r);
  if (!q.on) return;
  const double og = k.start - k.off;
  const float L = std::max(r.left(), 0.f), R = std::min(r.right(), bounds().width());
  c->save();
  c->clipRect(SkRect::MakeLTRB(r.left(), q.top, r.right(), r.bottom()));
  const auto kinds = song::pieceKinds(k.warp);
  for (size_t i = 0; i < kinds.size(); ++i) {
    const float a = std::max(xOf(og + k.warp[i].b), L), z = std::min(xOf(og + k.warp[i + 1].b), R);
    if (z - a < 4) continue;
    const bool sel = fS->pieceSelected(k, i);
    if (sel) {
      c->drawRect(SkRect::MakeLTRB(a, q.top, z, q.tags), fillP(withAlpha(x.th.accent, .55f)));
      c->drawRect(SkRect::MakeLTRB(a, q.tags, z, q.hits), fillP(withAlpha(x.th.accent, .10f)));
    }
    const double rate = rateOf(*fS->song(), k, i);
    const std::string name = kinds.size() > 1 || !kinds[i].empty() ? song::kindName(kinds[i].empty() ? k.warpMode : kinds[i]) : "";
    std::string times;
    if (std::fabs(rate - 1) >= .005) { char t[24]; std::snprintf(t, sizeof t, "\xC3\x97%.2f", rate); times = t; }
    const float nw = name.empty() ? 0 : textW(x, name, 9.5f), fw = times.empty() ? 0 : textW(x, times, 9.5f);
    float at = a + 6;
    const float y = q.top + 10.5f;
    const SkColor back = SkColorSetARGB(0x80, 0, 0, 0);
    const bool both = nw + fw + 17 < z - a;
    if (nw && (both || nw + 10 < z - a)) {
      if (!sel) c->drawRect(SkRect::MakeXYWH(at - 3, q.top + 1, nw + 6, kTag - 2), fillP(back));
      textAt(c, x, name, at, y, 9.5f, sel ? inkOn(x.th.accent) : kinds[i].empty() ? pageC(0xb0ffffff) : pageC(0xffffffff), false, !kinds[i].empty());
      at += nw + 7;
    }
    if (fw && (both || (!nw && fw + 10 < z - a))) {
      if (!sel) c->drawRect(SkRect::MakeXYWH(at - 3, q.top + 1, fw + 6, kTag - 2), fillP(back));
      const SkColor t = stretchTint(rate);
      textAt(c, x, times, at, y, 9.5f, sel ? inkOn(x.th.accent) : t ? SkColorSetA(t, 0xff) : pageC(0xb0ffffff));
    }
  }
  // the hits, as teeth along the foot; the ones set by hand in the accent colour
  c->drawRect(SkRect::MakeLTRB(L, q.hits, R, q.bottom), fillP(SkColorSetARGB(0x66, 0, 0, 0)));
  SkPathBuilder own, mine;
  float last = -1e9f;
  for (const HitMark& h : hitMarks(k)) {
    const float px = xOf(fS->song()->beatOfSecond(k, h.s));
    if (px < L - 6 || px > R + 6 || (!h.mine && px - last < 3)) continue;
    last = px;
    const bool hot = std::fabs(px - fHitHot) < .5f;
    const float w = hot ? 5.5f : 4.f, t = hot ? 10.f : 8.f;
    SkPathBuilder& b = h.mine ? mine : own;
    b.moveTo(px - w, q.bottom); b.lineTo(px + w, q.bottom); b.lineTo(px, q.bottom - t); b.close();
  }
  c->drawPath(own.detach(), fillP(pageC(0xc8ffffff)));
  c->drawPath(mine.detach(), fillP(x.th.accent));

  if (fS->pitchDraw || !k.pitch.empty()) {
    const bool on = fS->pitchDraw;
    const float y0 = pitchY(k, q, 0);
    if (on) {
      c->drawRect(SkRect::MakeLTRB(L, q.tags, R, q.hits), fillP(SkColorSetARGB(0x70, 0, 0, 0)));
      const unsigned m = fS->pitchInKey && fS->keySteps ? fS->keySteps() & 0xFFF : 0;
      const float st = std::fabs(pitchY(k, q, 1) - y0);
      if (st > 3) for (int v = -48; v <= 48; ++v) {
        const float y = pitchY(k, q, v);
        if (v && (y <= q.tags + 1 || y >= q.hits - 1 || std::fabs(pitchY(k, q, v - (v > 0 ? 1 : -1)) - y) < 1)) continue;
        const bool in = !m || (m >> (((v % 12) + 12) % 12) & 1);
        c->drawRect(SkRect::MakeLTRB(L, std::round(y), R, std::round(y) + 1), fillP(pageC(v % 12 == 0 ? 0x66ffffff : in ? 0x2effffff : 0x0dffffff)));
      }
    }
    const SkColor ink = pageC(on ? 0xffff8ad8 : 0xb0ff8ad8);
    SkPathBuilder b;
    b.moveTo(L - 2, pitchY(k, q, song::pitchAt(k.pitch, beatAt(L - 2) - og)));
    for (const auto& p : k.pitch) if (const float px = xOf(og + p.first); px > L - 2 && px < R + 2) b.lineTo(px, pitchY(k, q, p.second));
    b.lineTo(R + 2, pitchY(k, q, song::pitchAt(k.pitch, beatAt(R + 2) - og)));
    SkPaint lp = lineP(ink, on ? 2.f : 1.4f);
    lp.setAntiAlias(true);
    c->drawPath(b.detach(), lp);
    if (on)
      for (size_t i = 0; i < k.pitch.size(); ++i) {
        const float px = xOf(og + k.pitch[i].first), py = pitchY(k, q, k.pitch[i].second);
        if (px < L - 6 || px > R + 6) continue;
        const bool held = fG == G::PitchDot && fClipId == k.id && fDotIdx == (int)i;
        c->drawCircle(px, py, held ? 5.5f : 4.f, fillP(held ? pageC(0xffffffff) : ink));
        if (held) {
          char t[32];
          std::snprintf(t, sizeof t, std::fabs(k.pitch[i].second - std::round(k.pitch[i].second)) < .01 ? "%+.0f st" : "%+.2f st", k.pitch[i].second);
          const float tw = textW(x, t, 11) + 12, tx = std::clamp(px + 9, L + 2, std::max(L + 2, R - tw - 2)), ty = std::clamp(py - 24, q.tags + 1, std::max(q.tags + 1, q.hits - 20));
          c->drawRoundRect(SkRect::MakeXYWH(tx, ty, tw, 18), 5, 5, fillP(pageC(0xe0080a12)));
          textAt(c, x, t, tx + 6, ty + 13, 11, pageC(0xffffffff), false, true);
        }
      }
  }
  c->restore();
  if (const SkRect b = markerButton(k, q); !b.isEmpty()) {
    c->drawRoundRect(b, 4, 4, fillP(pageC(0xffffffff)));
    SkPathBuilder a;
    a.moveTo(b.centerX() - 3.5f, b.centerY() - 1.8f); a.lineTo(b.centerX() + 3.5f, b.centerY() - 1.8f); a.lineTo(b.centerX(), b.centerY() + 2.6f); a.close();
    c->drawPath(a.detach(), fillP(pageC(0xff14161a)));
  }
}

// a press in the warp view that is not for a marker; true = taken
bool ArrTimeline::warpPress(const PointerEvent& e, SkPoint p, const song::Clip& k, const SkRect& r) {
  const WarpRows q = warpRows(k, r);
  if (!q.on || e.button != 0) return false;
  song::Song* S = fS->song();
  const std::string id = k.id;
  const double og = k.start - k.off;
  if (const SkRect b = markerButton(k, q); !b.isEmpty() && b.makeOutset(2, 2).contains(p.x(), p.y())) {
    fG = G::None;
    double s = 0;
    for (const song::WarpPt& w : k.warp) if (fS->warpPicked(k, w.s)) s = w.s;
    const SkRect wr = winRect();
    if (window()) openMenu(*window(), fS->markerItems(id, s), {wr.left() + b.left(), wr.top() + b.bottom() + 4});
    return true;
  }
  if (p.y() >= q.hits && p.y() <= q.bottom + 1) {  // the row of hits
    fG = G::None;
    const HitMark* at = nullptr;
    const auto all = hitMarks(k);
    float best = 7;
    for (const HitMark& h : all) if (const float d = std::fabs(xOf(S->beatOfSecond(k, h.s)) - p.x()); d < best) { best = d; at = &h; }
    song::WarpHow h = k.warpHow;
    if (at && (e.mods & kAlt)) {  // away with it
      if (at->mine) std::erase_if(h.add, [&](double s) { return std::fabs(s - at->s) < 1e-6; });
      else h.cut.push_back(at->s);
      if (S->setWarpHow(id, h, "Remove hit", false)) fS->edited();
      return true;
    }
    if (!at && e.clicks >= 2) {
      const double s = S->secondOfBeat(k, beatAt(p.x()));
      if (s <= k.warp.front().s || s >= k.warp.back().s) return true;
      const size_t n = h.cut.size();
      std::erase_if(h.cut, [&](double c) { return std::fabs(c - s) < .03; });  // one that was taken away comes back
      if (h.cut.size() == n) h.add.push_back(s);
      if (S->setWarpHow(id, h, "Add hit", false)) fS->edited();
      return true;
    }
    if (at) {  // pulled: a marker on the hit, moved from there
      fWarp0 = k.warp;
      fDotIdx = -1;
      fPickClick = -1;
      fWarpNew = S->beatOfSecond(k, at->s) - og;
      for (size_t i = 0; i < k.warp.size(); ++i) if (std::fabs(k.warp[i].s - at->s) < .012) fDotIdx = (int)i;
      if (fDotIdx >= 0) fS->pickWarp(k, k.warp[(size_t)fDotIdx].s, false);
      fHitPress = true;
      fG = G::Warp;
    }
    return true;
  }
  if (fS->pitchDraw && p.y() > q.top && p.y() < q.hits) {
    fG = G::PitchDot;
    fPitch0 = k.pitch;
    fDotIdx = -1;
    float best = 9;
    for (size_t i = 0; i < k.pitch.size(); ++i) {
      const float d = std::hypot(xOf(og + k.pitch[i].first) - p.x(), pitchY(k, q, k.pitch[i].second) - p.y());
      if (d < best) { best = d; fDotIdx = (int)i; }
    }
    if (e.clicks >= 2 && fDotIdx >= 0) {
      fPitch0.erase(fPitch0.begin() + fDotIdx);
      fG = G::None;
      fDotIdx = -1;
      if (S->setPitchLine(id, fPitch0, false)) fS->edited();
      return true;
    }
    if (fDotIdx < 0) {
      const bool free = e.mods & (kAlt | kPrimary);
      const double at = fS->wzSnapBeat(beatAt(p.x()), free, id) - og, v = snapSemis(fS, pitchV(k, q, p.y()), free);
      if ((e.mods & kShift) || fPitch0.empty()) {  // a jump: what was there goes on up to here
        const double was = song::pitchAt(fPitch0, at);
        size_t i = 0;
        while (i < fPitch0.size() && fPitch0[i].first <= at) ++i;
        if (std::fabs(was - v) > 1e-6) fPitch0.insert(fPitch0.begin() + (long)i++, {at, was});
        fPitch0.insert(fPitch0.begin() + (long)i, {at, v});
        fDotIdx = (int)i;
      } else {
        size_t i = 0;
        while (i < fPitch0.size() && fPitch0[i].first <= at) ++i;
        fPitch0.insert(fPitch0.begin() + (long)i, {at, v});
        fDotIdx = (int)i;
      }
      if (S->setPitchLine(id, fPitch0, true)) fS->liveEdited();
      fMoved = true;
    }
    invalidate(r);
    return true;
  }
  return false;
}

void ArrTimeline::pitchDrag(SkPoint p, uint32_t mods) {
  song::Song* S = fS->song();
  int a, b;
  if (!S->findClip(fClipId, a, b) || fDotIdx < 0 || fDotIdx >= (int)fPitch0.size()) return;
  const song::Clip& k = S->tracks[(size_t)a].clips[(size_t)b];
  const WarpRows q = warpRows(k, clipRect(a, b));
  if (!q.on) return;
  const bool free = mods & (kAlt | kPrimary);
  const size_t i = (size_t)fDotIdx;
  double x = fS->wzSnapBeat(beatAt(p.x()), free, fClipId) - (k.start - k.off);
  const double was = fPitch0[i].first;
  // the other half of a jump goes along; no dot passes its neighbour
  size_t l = i, r = i;
  while (l > 0 && fPitch0[l - 1].first == was) --l;
  while (r + 1 < fPitch0.size() && fPitch0[r + 1].first == was) ++r;
  x = std::clamp(x, l ? fPitch0[l - 1].first + 1 / 64.0 : -1e9, r + 1 < fPitch0.size() ? fPitch0[r + 1].first - 1 / 64.0 : 1e9);
  for (size_t j = l; j <= r; ++j) fPitch0[j].first = x;
  fPitch0[i].second = snapSemis(fS, pitchV(k, q, p.y()), free);
  if (S->setPitchLine(fClipId, fPitch0, true)) fS->liveEdited();
  invalidate(clipRect(a, b));
}

void ArrTimeline::hoverHit(SkPoint p) {
  float hot = -1e9f;
  if (fS->tool == ArrangeScreen::Tool::Warp && fHover.clip >= 0 && fHover.track >= 0) {
    const song::Clip& k = fS->song()->tracks[(size_t)fHover.track].clips[(size_t)fHover.clip];
    const SkRect r = clipRect(fHover.track, fHover.clip);
    if (const WarpRows q = warpRows(k, r); q.on && p.y() >= q.hits) {
      float best = 7;
      for (const HitMark& h : hitMarks(k)) { const float x = xOf(fS->song()->beatOfSecond(k, h.s)); if (std::fabs(x - p.x()) < best) { best = std::fabs(x - p.x()); hot = x; } }
    }
  }
  if (hot == fHitHot) return;
  fHitHot = hot;
  if (fHover.clip >= 0) invalidate(clipRect(fHover.track, fHover.clip));
}

// ---- the picked pieces

bool ArrangeScreen::pieceSelected(const song::Clip& c, size_t i) const {
  if (i + 1 >= c.warp.size()) return false;
  for (double s : warpPieces) if (s + c.wgO >= c.warp[i].s && s + c.wgO < c.warp[i + 1].s) return true;
  return false;
}
void ArrangeScreen::pickPiece(const song::Clip& c, double beat, bool more) {
  size_t i = 0;
  while (i + 2 < c.warp.size() && c.warp[i + 1].b <= beat) ++i;
  if (c.warp.size() < 3) { warpPieces.clear(); return; }
  const bool was = pieceSelected(c, i);
  const double lo = c.warp[i].s - c.wgO, hi = c.warp[i + 1].s - c.wgO;
  if (!more) warpPieces.clear();
  std::erase_if(warpPieces, [&](double s) { return s >= lo && s < hi; });
  if (!was) warpPieces.push_back((lo + hi) / 2);
  if (fWarpBar) fWarpBar->sync();
  fTimeline->invalidate();
}
std::vector<double> ArrangeScreen::pickedPieces() const {  // in seconds of the open clip's recording
  int t, c;
  std::vector<double> r;
  if (!fSong || !fWarpBar || !fSong->findClip(fWarpBar->clipId(), t, c)) return r;
  const song::Clip& k = fSong->tracks[(size_t)t].clips[(size_t)c];
  for (double s : warpPieces) if (k.warp.size() > 1 && s + k.wgO >= k.warp.front().s && s + k.wgO < k.warp.back().s) r.push_back(s + k.wgO);
  std::sort(r.begin(), r.end());
  return r;
}

// the pitch pill's list
std::vector<MenuItem> ArrangeScreen::pitchItems(const std::string& id) {
  std::vector<MenuItem> items;
  int t, c;
  if (!fSong || !fSong->findClip(id, t, c)) return items;
  const bool line = !fSong->tracks[(size_t)t].clips[(size_t)c].pitch.empty();
  auto step = [&](const char* l, double by, const char* key) {
    MenuItem m;
    m.label = l;
    m.shortcut = key;
    m.run = [this, id, by] { if (fSong->transposeClips({id}, by)) edited(); };
    items.push_back(m);
  };
  step("Up a Semitone", 1, "\xE2\x86\x91");
  step("Down a Semitone", -1, "\xE2\x86\x93");
  step("Up an Octave", 12, "\xE2\x87\xA7\xE2\x86\x91");
  step("Down an Octave", -12, "\xE2\x87\xA7\xE2\x86\x93");
  items.push_back({"-"});
  MenuItem d;
  d.label = "Draw Pitch Line";
  d.tip = "Click: add a dot. Drag: move it. Shift: a jump. Double-click a dot: delete it";
  d.check = true;
  d.checked = pitchDraw;
  d.run = [this] { pitchDraw = !pitchDraw; if (fWarpBar) fWarpBar->sync(); fTimeline->invalidate(); };
  items.push_back(d);
  MenuItem s;
  s.label = "Snap to Song Key";
  s.check = true;
  s.checked = pitchInKey;
  s.run = [this] { pitchInKey = !pitchInKey; if (onWarpPrefs) onWarpPrefs(); fTimeline->invalidate(); };
  items.push_back(s);
  MenuItem x;
  x.label = "Clear Pitch Line";
  x.disabled = !line;
  x.run = [this, id] { if (fSong->setPitchLine(id, {}, false)) edited(); };
  items.push_back(x);
  return items;
}
}  // namespace fn::ui
