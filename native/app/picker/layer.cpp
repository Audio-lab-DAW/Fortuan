#include "picker/layer.h"

#include <algorithm>
#include <cmath>

#include "arrange/draw_util.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"

namespace fn::picker {
using ui::Ctx;
using ui::fillP;
using ui::lineP;
using ui::mix;
using ui::textAt;
using ui::withAlpha;

const Style& style() { static const Style s; return s; }

namespace {
// critically damped: there after about `response` seconds, never past it
ui::Spring spring(float response) {
  ui::Spring s;
  const float w = 6.2831853f / response;
  s.stiff = w * w;
  s.damp = 2 * w;
  return s;
}
SkFont fontOf(const TextKit& t, float size) { SkFont f = t.ui(); f.setSize(size); return f; }
float widthOf(const TextKit& t, const std::string& s, float size) { return utf8::width(fontOf(t, size), s); }
std::string fitted(const TextKit& t, const std::string& s, float size, float room) {
  const SkFont f = fontOf(t, size);
  if (utf8::width(f, s) <= room) return s;
  std::string k = s;
  while (!k.empty() && utf8::width(f, k + "…") > room) utf8::pop(k);
  while (!k.empty() && k.back() == ' ') k.pop_back();
  return k + "…";
}
SkRRect box(const SkRect& r, float corner) { return SkRRect::MakeRectXY(r, corner, corner); }
void line(SkCanvas* c, const SkRRect& r, SkColor col, float w = 1) {
  SkPaint p = lineP(col, w);
  p.setAntiAlias(true);
  SkRRect q = r;
  q.inset(w / 2, w / 2);
  c->drawRRect(q, p);
}
void tri(SkCanvas* c, SkPoint a, SkPoint b, SkPoint d, SkColor col) {
  const SkPoint v[3] = {a, b, d};
  c->drawPath(SkPath::Polygon({v, 3}, true), fillP(col));
}
void panel(SkCanvas* c, const Ctx& x, const SkRect& r, float corner) {
  c->drawRRect(box(r, corner), fillP(x.th.panel | 0xff000000));
  line(c, box(r, corner), x.th.tipEdge);
}
SkColor blend(SkColor from, SkColor to, float t) { return ui::mix(to, from, t); }
SkColor lampOf(const ui::Theme& th, SkColor own) { return own ? ui::litColor(th, own) : th.accent; }
SkRect join(SkRect a, const SkRect& b) { a.join(b); return a; }
}  // namespace

// ============================================================================================ the first picker

bool Board::named(int i) const {
  const Face& f = faces[(size_t)i];
  if (p.slots[(size_t)i].empty()) return false;
  return p.labels == Labels::Text || p.labels == Labels::Both || !f.icon || (p.labels == Labels::Mix && (!f.clear || p.shape == Shape::Column));  // a column is read: its names stand under each other
}

Board::Board(const Picker& pick, Actions& a, const ui::Theme&, const TextKit& text, SkPoint at, SkSize room) : p(pick) {
  const Style& S = style();
  refresh(a);
  std::vector<SkSize> sizes;
  for (int i = 0; i < (int)p.slots.size(); ++i) {
    const Face& f = faces[(size_t)i];
    const bool pic = f.icon && p.labels != Labels::Text;
    const float w = named(i) ? std::min(S.mostText, std::ceil(widthOf(text, f.text, S.text))) : 0;
    if (p.shape == Shape::Column) sizes.push_back({named(i) ? std::max(S.rowW, w + (pic ? 46 : 22)) : 40, S.rowH});
    else if (!named(i)) sizes.push_back({S.boxW, p.labels == Labels::Text ? S.textH : S.boxH});
    else if (!pic) sizes.push_back({std::max(S.bothW, w + 20), S.textH});
    else sizes.push_back({std::max(S.bothW, w + 14), S.bothH});
  }
  Metrics m = S.place;
  if (p.look == Look::Joined) { m.gap = p.shape == Shape::Grid || p.shape == Shape::Column || p.shape == Shape::Row ? 0 : 2; m.margin += 4; }
  L = layOut(p.shape, sizes, at, room, p.size, m);
}

void Board::refresh(Actions& a) {
  faces.clear();
  kinds.clear();
  for (const Slot& s : p.slots) { faces.push_back(a.face(s)); kinds.push_back(a.kind(s)); }
}

void Board::slot(SkCanvas* c, const Ctx& x, int i, const Pose& pose, float heat) const {
  const Style& S = style();
  const ui::Theme& th = x.th;
  const Face& f = faces[(size_t)i];
  const Spot& s = L.spots[(size_t)i];
  const bool joined = p.look == Look::Joined, empty = p.slots[(size_t)i].empty(), wedge = joined && L.rings;
  const float o = pose.open, k = L.scale, way = S.from + (1 - S.from) * o;
  const float z = (S.scaleFrom + (1 - S.scaleFrom) * o) * (joined ? 1 : 1 + S.grow * heat);
  SkAutoCanvasRestore back(c, true);
  const SkPoint at = L.mid + (s.c() - L.mid) * way;
  const SkRect r = SkRect::MakeXYWH(-s.r.width() / 2 / k, -s.r.height() / 2 / k, s.r.width() / k, s.r.height() / k);
  const float corner = ui::ctlCorner(S.corner);
  const SkColor ground = th.panel | 0xff000000;
  if (wedge) {
    const float in = (L.radius[s.ring] - L.thick / 2) * way, out = (L.radius[s.ring] + L.thick / 2 + 4 * k) * way;
    SkPathBuilder b;
    b.arcTo(SkRect::MakeXYWH(L.mid.x() - out, L.mid.y() - out, out * 2, out * 2), s.a0 - 90, s.a1 - s.a0, true);
    b.arcTo(SkRect::MakeXYWH(L.mid.x() - in, L.mid.y() - in, in * 2, in * 2), s.a1 - 90, s.a0 - s.a1, false);
    b.close();
    const SkPath w = b.detach();
    c->drawPath(w, fillP(blend(ground, th.accentFill, empty ? heat * 0.4f : heat)));
    SkPaint e = lineP(th.tipEdge);
    e.setAntiAlias(true);
    c->drawPath(w, e);
  }
  c->translate(at.x(), at.y());
  c->scale(k * z, k * z);
  if (!wedge) {
    if (empty) {
      if (heat > 0.01f) c->drawRRect(box(r, joined ? 0 : corner), fillP(withAlpha(th.accentFill, heat * 0.35f)));
      else c->drawRRect(box(r, joined ? 0 : corner), fillP(withAlpha(ground, joined ? 1 : 0.72f)));
    } else c->drawRRect(box(r, joined ? 0 : corner), fillP(blend(ground, th.accentFill, heat)));
    line(c, box(r, joined ? 0 : corner), joined ? th.line : blend(th.tipEdge, th.accentFill, empty ? 0 : heat));
  }
  if (empty) {
    SkPaint q = lineP(blend(th.mut, th.ink, heat), 1.4f);
    q.setAntiAlias(true);
    c->drawLine(-5, 0, 5, 0, q);
    c->drawLine(0, -5, 0, 5, q);
    return;
  }
  const SkColor lamp = lampOf(th, f.lit);
  const SkColor own = f.dim ? th.dis : f.on ? lamp : f.family == ui::Family::Plain ? th.ink : ui::familyColor(th, f.family);
  const SkColor lit = f.dim ? withAlpha(th.onAccent, 0.55f) : th.onAccent;
  const SkColor pic = blend(own, lit, heat), ink = blend(f.dim ? th.dis : th.ink, lit, heat);
  const bool words = named(i), picture = f.icon && p.labels != Labels::Text;
  if (p.shape == Shape::Column) {
    float tx = r.left() + 10;
    if (picture) {
      const float w = 16, l = words ? r.left() + 9 : -w / 2;
      f.icon(c, SkRect::MakeXYWH(l, -w / 2, w, w), pic);
      tx = r.left() + 33;
    }
    if (words) textAt(c, x, fitted(x.text, f.text, 12, r.right() - 12 - tx), tx, 4.3f, 12, ink);
  } else {
    const float w = words ? 17 : S.icon;
    if (picture) f.icon(c, SkRect::MakeXYWH(-w / 2, words ? r.top() + 8 : -w / 2, w, w), pic);
    if (words) {
      const std::string t = fitted(x.text, f.text, S.text, r.width() - 8);
      textAt(c, x, t, -widthOf(x.text, t, S.text) / 2, picture ? r.bottom() - 9 : 4, S.text, ink);
    }
  }
  if (f.on) {  // the tool in the hand, a switch that is on: a bar at its foot
    const SkRect b = p.shape == Shape::Column ? SkRect::MakeXYWH(r.left(), r.top() + 5, 3, r.height() - 10) : SkRect::MakeXYWH(-9, r.bottom() - (wedge ? 5 : 3), 18, 2);
    c->drawRect(b, fillP(blend(lamp, lit, heat)));
  }
  const SkColor sign = blend(th.lab, lit, heat);
  const float e = S.mark, cx = r.right() - 4, cy = r.bottom() - 4;
  if (kinds[(size_t)i] == Kind::More || kinds[(size_t)i] == Kind::Other) tri(c, {cx, cy - e}, {cx, cy}, {cx - e, cy}, sign);
  if (kinds[(size_t)i] == Kind::Slide) {
    const float h = 3.2f, mx = cx - h + 0.5f, my = r.top() + 10;
    tri(c, {mx - h, my - 1.5f}, {mx, my - 1.5f - h * 1.2f}, {mx + h, my - 1.5f}, sign);
    tri(c, {mx - h, my + 1.5f}, {mx, my + 1.5f + h * 1.2f}, {mx + h, my + 1.5f}, sign);
  }
}

void Board::paint(SkCanvas* c, const Ctx& x, const Pose& pose) const {
  const ui::Theme& th = x.th;
  const auto heat = [&](int i) { return pose.heat ? (*pose.heat)[(size_t)i] : i == pose.hover ? 1.f : 0.f; };
  if (L.rings && pose.hub && pose.only < 0) {  // the place the hand came from, and the way it points
    const float r = L.dead - 3;
    c->drawCircle(L.mid, r, fillP(withAlpha(th.panel, 0.8f * pose.open)));
    SkPaint q = lineP(withAlpha(th.lab, 0.7f * pose.open), 1);
    q.setAntiAlias(true);
    c->drawCircle(L.mid, r, q);
    for (int i = 0; i < (int)L.spots.size(); ++i) {
      if (heat(i) < 0.02f) continue;
      const Spot& s = L.spots[(size_t)i];
      SkPaint w = lineP(withAlpha(th.accent, heat(i)), 2);
      w.setAntiAlias(true);
      c->drawLine(along(L.mid, s.a, r), along(L.mid, s.a, std::max(r, r + (L.radius[0] - L.thick / 2 - 6 - r) * heat(i))), w);
    }
  }
  if (p.look == Look::Joined && !L.rings && p.shape != Shape::Honey && pose.only < 0) {
    const float way = style().from + (1 - style().from) * pose.open;
    const SkRect b = L.bounds();
    const SkPoint m = L.mid + (SkPoint{b.centerX(), b.centerY()} - L.mid) * way;
    panel(c, x, SkRect::MakeXYWH(m.x() - b.width() * way / 2, m.y() - b.height() * way / 2, b.width() * way, b.height() * way).makeOutset(3, 3), ui::cardCorner(6));
  }
  for (int turn = 0; turn < 2; ++turn)  // the pointed one is bigger: over its neighbours
    for (int i = 0; i < (int)L.spots.size(); ++i)
      if ((heat(i) > 0.01f) == (turn == 1) && (pose.only < 0 || pose.only == i) && pose.but != i) slot(c, x, i, pose, heat(i));
}

SkRect Board::captionArea(SkSize room) const {
  const Style& S = style();
  SkPoint at = L.mid;
  if (L.open) at = along(L.mid, L.turn + 180, S.capOff);
  else if (!L.rings) {
    const SkRect b = L.bounds();
    at = {b.centerX(), b.top() - 10 - S.capH / 2};
    if (at.y() - S.capH / 2 < 4) at.fY = b.bottom() + 10 + S.capH / 2;
  }
  const float w = L.rings && !L.open ? std::max(60.f, 2 * (L.radius[0] - L.thick / 2) - 8) : 260;
  SkRect r = SkRect::MakeXYWH(at.x() - w / 2, at.y() - S.capH / 2, w, S.capH);
  if (r.top() < 4) r.offset(0, 4 - r.top());
  if (r.bottom() > room.height() - 4) r.offset(0, room.height() - 4 - r.bottom());
  return r;
}

void Board::caption(SkCanvas* c, const Ctx& x, int i, SkSize room) const {
  if (i < 0 || i >= (int)faces.size()) return;
  const Style& S = style();
  const Face& f = faces[(size_t)i];
  const bool empty = p.slots[(size_t)i].empty();
  if (!L.rings && named(i) && f.value.empty() && f.key.empty()) return;  // it stands on the slot
  const SkRect a = captionArea(room);
  const std::string name = fitted(x.text, empty ? "Empty" : f.text, S.capText, a.width() - 20);
  const float nw = widthOf(x.text, name, S.capText);
  float w = nw + 20;
  std::string value = empty ? "" : f.value, key = empty ? "" : f.key;
  auto size = [&] { return nw + 20 + (value.empty() ? 0 : widthOf(x.text, value, S.capText) + 8) + (key.empty() ? 0 : widthOf(x.text, key, 11) + 20); };
  if (size() > a.width()) key.clear();
  if (size() > a.width()) value.clear();
  w = std::ceil(size());
  float l = std::round(a.centerX() - w / 2);
  l = std::max(4.f, std::min(l, room.width() - 4 - w));
  const SkRect r = SkRect::MakeXYWH(l, std::round(a.top()), w, a.height());
  c->drawRRect(box(r, ui::ctlCorner(5)), fillP(x.th.tip | 0xff000000));
  line(c, box(r, ui::ctlCorner(5)), x.th.tipEdge);
  const float y = r.centerY() + 4.6f;
  float at = r.left() + 10;
  textAt(c, x, name, at, y, S.capText, f.dim || empty ? withAlpha(x.th.tipInk, 0.55f) : x.th.tipInk);
  at += nw;
  if (!value.empty()) { textAt(c, x, value, at + 8, y, S.capText, withAlpha(x.th.tipInk, 0.66f)); at += widthOf(x.text, value, S.capText) + 8; }
  if (!key.empty()) {
    const float kw = widthOf(x.text, key, 11);
    c->drawRRect(box(SkRect::MakeXYWH(at + 8, r.centerY() - 8, kw + 10, 16), ui::markCorner(3)), fillP(withAlpha(x.th.tipInk, 0.13f)));
    textAt(c, x, key, at + 13, r.centerY() + 4, 11, withAlpha(x.th.tipInk, 0.8f));
  }
}

// ============================================================================================ the second picker

void ListBox::build(List l, int i, SkRect near_, bool leftward, const ui::Theme&, const TextKit& text, SkSize room) {
  const Style& S = style();
  list = std::move(l);
  slot = i;
  from = near_;
  float w = 0, h = 0;
  const int n = (int)list.rows.size();
  if (list.swatches) {
    w = 6 * (S.swatch + 4) + 12;
    h = S.listHead + (float)((n + 5) / 6) * (S.swatch + 4) + 8;
  } else {
    for (const Row& q : list.rows) w = std::max(w, widthOf(text, q.text, 12) + (float)std::min(q.depth, 6) * 12 + (q.icon ? 24 : 0) + (list.sign ? 34 : 14) + S.listBar + 16);
    w = std::ceil(std::clamp(w, S.listMin, S.listMost));
    h = S.listHead + (float)std::max(n, 1) * S.listRow + 4;
  }
  const float edge = 8, high = std::min(h, room.height() - 2 * edge);
  most = h - high;
  // away from the other slots, so that the way back to them is free; the other side where that has no room
  const bool fitsLeft = from.left() - S.listGap - w >= edge, fitsRight = from.right() + S.listGap + w <= room.width() - edge;
  left = leftward ? fitsLeft || !fitsRight : !fitsRight && fitsLeft;
  const float lx = left ? from.left() - S.listGap - w : std::max(edge, std::min(from.right() + S.listGap, room.width() - edge - w));
  // the row that counts now (the selected track, this part) beside the hand
  int on = -1;
  if (!list.toggles && !list.swatches) for (int q = 0; q < n && on < 0; ++q) if (list.rows[(size_t)q].on) on = q;
  float ty = from.centerY() - (on < 0 ? high / 2 : S.listHead + ((float)on + 0.5f) * S.listRow);
  scroll = 0;
  if (most > 0 && on >= 0) { scroll = std::clamp(((float)on + 0.5f) * S.listRow - (high - S.listHead) / 2, 0.f, most); ty = edge; }
  ty = std::round(std::clamp(ty, edge, std::max(edge, room.height() - edge - high)));
  r = SkRect::MakeXYWH(std::round(lx), ty, w, high);
}

SkRect ListBox::rows() const { return SkRect::MakeLTRB(r.left(), r.top() + style().listHead, r.right(), r.bottom() - 2); }
SkRect ListBox::row(int i) const {
  const Style& S = style();
  if (list.swatches) return SkRect::MakeXYWH(r.left() + 8 + (float)(i % 6) * (S.swatch + 4), r.top() + S.listHead + (float)(i / 6) * (S.swatch + 4), S.swatch, S.swatch);
  return SkRect::MakeXYWH(r.left(), r.top() + S.listHead + (float)i * S.listRow - scroll, r.width(), S.listRow);
}
SkRect ListBox::clear() const { return list.any ? SkRect::MakeXYWH(r.right() - 60, r.top(), 60, style().listHead) : SkRect::MakeEmpty(); }
int ListBox::at(SkPoint p) const {
  if (clear().contains(p.x(), p.y())) return kClear;
  // a hand that shoots past the outer edge still means the row
  const SkRect a = rows();
  if (p.y() < a.top() || p.y() >= a.bottom() || p.x() < r.left() - (left ? 40 : 0) || p.x() > r.right() + (left ? 0 : 40)) return kNone;
  for (int i = 0; i < (int)list.rows.size(); ++i)
    if (const SkRect q = row(i); p.y() >= q.top() && p.y() < q.bottom() + (list.swatches ? 4 : 0) && (!list.swatches || (p.x() >= q.left() - 2 && p.x() < q.right() + 2))) return i;
  return kNone;
}
bool ListBox::holds(SkPoint p) const {
  SkRect wide = r.makeOutset(10, 14);
  if (left) wide.fLeft -= 32; else wide.fRight += 32;
  return wide.contains(p.x(), p.y()) || from.makeOutset(4, 4).contains(p.x(), p.y());
}

void ListBox::paint(SkCanvas* c, const Ctx& x, int hover) const {
  const Style& S = style();
  const ui::Theme& th = x.th;
  panel(c, x, r, ui::cardCorner(6));
  const float base = r.top() + S.listHead / 2 + 4.3f;
  textAt(c, x, list.title, r.left() + 12, base, 12, th.lab, false, true);
  if (list.any) {
    const bool on = hover == kClear;
    const SkRect q = SkRect::MakeXYWH(r.right() - 54, r.top() + 5, 48, 20);
    c->drawRRect(box(q, ui::ctlCorner(4)), fillP(on ? th.accentFill : th.strip));
    textAt(c, x, "Clear", q.centerX() - widthOf(x.text, "Clear", 12) / 2, q.centerY() + 4.3f, 12, on ? th.onAccent : th.ink);
  }
  if (list.rows.empty()) { textAt(c, x, "Nothing here yet", r.left() + 12, r.top() + S.listHead + 17, 12, th.mut); return; }
  SkAutoCanvasRestore back(c, true);
  c->clipRect(rows().makeInset(1, 0));
  const SkRect view = rows();
  for (int i = 0; i < (int)list.rows.size(); ++i) {
    const Row& q = list.rows[(size_t)i];
    const SkRect b = row(i);
    if (b.bottom() < view.top() || b.top() > view.bottom()) continue;
    const SkColor own = q.color ? th.clipCol(q.color) : 0;
    if (list.swatches) {
      c->drawRRect(box(b, ui::ctlCorner(4)), fillP(own));
      if (i == hover || q.on) line(c, box(b.makeOutset(i == hover ? 2.f : 0.f, i == hover ? 2.f : 0.f), ui::ctlCorner(5)), i == hover ? th.accent : th.ink, 2);
      continue;
    }
    const bool lit = i == hover, mine = q.on && !list.toggles;  // the one it is now, of a list where one counts
    if (lit) c->drawRect(b.makeInset(1, 0), fillP(th.accentFill));
    else if (mine) c->drawRect(b.makeInset(1, 0), fillP(withAlpha(th.accent, 0.2f)));
    float l = b.left() + 8 + (float)std::min(q.depth, 6) * 12;
    if (own) c->drawRect(SkRect::MakeXYWH(l, b.top() + 4, S.listBar, b.height() - 8), fillP(own));
    if (own) l += S.listBar + 8; else l += 4;
    if (q.icon) { q.icon(c, SkRect::MakeXYWH(l, b.centerY() - 7.5f, 15, 15), lit ? th.onAccent : own ? own : th.lab); l += 23; }
    const float end = b.right() - (list.sign ? 32 : 12);
    textAt(c, x, fitted(x.text, q.text, 12, end - l), l, b.centerY() + 4.3f, 12, lit ? th.onAccent : th.ink);
    if (list.sign) {  // the same lamp as in the track's header
      const SkRect k = SkRect::MakeXYWH(b.right() - 27, b.centerY() - 8, 18, 16);
      const std::string s(1, list.sign);
      const SkColor face = ui::litColor(th, list.lit);
      if (q.on) c->drawRRect(box(k, ui::ctlCorner(3)), fillP(face));
      else line(c, box(k, ui::ctlCorner(3)), lit ? withAlpha(th.onAccent, 0.6f) : th.tipEdge);
      if (q.on && lit) line(c, box(k, ui::ctlCorner(3)), th.onAccent);
      textAt(c, x, s, k.centerX() - widthOf(x.text, s, 10.5f) / 2, k.centerY() + 3.8f, 10.5f, q.on ? ui::inkOn(face) : lit ? th.onAccent : th.mut, false, true);
    }
  }
  if (most > 0) {
    const float h = view.height() * view.height() / (view.height() + most);
    c->drawRect(SkRect::MakeXYWH(r.right() - 4, view.top() + (view.height() - h) * scroll / most, 2, h), fillP(withAlpha(th.ink, 0.35f)));
  }
}

// ============================================================================================ the layer

Layer::Layer(const Picker& p, Actions& a, ui::Window& w, SkPoint at, std::shared_ptr<Layer*> cell)
    : A(a), fB(p, a, w.theme(), w.text(), at, w.size()), fCell(std::move(cell)), fRoom(w.size()) {
  ownSize = wholeWindow = true;
  movable = false;
  onTop = true;
  dimsUnder = false;
  outset = 0;
  stays = true;  // its keys go through the gesture
  const Style& S = style();
  fOpen = spring(S.open);
  fSecond = spring(S.second);
  fHeat.assign(p.slots.size(), spring(S.light));
  fHeatNow.assign(p.slots.size(), 0.f);
  fOpen.aim(1);
  fFade.aim(1, S.fade);
}
Layer::~Layer() { if (*fCell == this) *fCell = nullptr; }

void Layer::fitTo(SkSize s) {
  if (s == fFit) return;  // setting a size asks for a layout: said again in every layout, the window would draw for ever
  fFit = s;
  width(s.width());
  height(s.height());
}

void Layer::wakeUp() { fMoves = true; animate(); }

SkRect Layer::all() const {
  SkRect r = fB.L.bounds().makeOutset(12, 12);
  if (fB.L.rings) r.join(SkRect::MakeXYWH(fB.L.mid.x() - 20, fB.L.mid.y() - 20, 40, 40));
  r.join(fB.captionArea(fRoom).makeOutset(2, 2));
  if (fListOn) r.join(fBox.r.makeOutset(18, 4));
  if (fSlide >= 0) r.join(slideArea());
  if (fLeaving && fChosen >= 0) r.join(SkRect::MakeXYWH(fTo.x() - 30, fTo.y() - 30, 60, 60));
  return r;
}

void Layer::point(int slot) {
  if (slot == fHover) return;
  for (int i : {fHover, slot}) if (i >= 0) { fHeat[(size_t)i].aim(i == slot ? 1.f : 0.f); invalidate(fB.area(i)); }
  fHover = slot;
  invalidate(fB.captionArea(fRoom).makeOutset(2, 2));
  if (fB.p.shape != Shape::Grid && fB.captionArea(fRoom).width() < 260) invalidate(fB.captionArea(fRoom).makeOutset(100, 2));
  wakeUp();
}

void Layer::openList(int slot, List l, SkPoint pointer) {
  point(slot);
  // beside the slot; a hand that is far out on the slot's direction gets it where it is
  SkRect from = fB.L.spots[(size_t)slot].r;
  if (!from.makeOutset(40, 40).contains(pointer.x(), pointer.y())) from = SkRect::MakeXYWH(pointer.x() - 10, pointer.y() - 10, 20, 20);
  fBox.build(std::move(l), slot, from, from.centerX() < fB.L.mid.x() - 12, window()->theme(), window()->text(), fRoom);
  fListOn = true;
  fRow = ListBox::kNone;
  fSecond = spring(style().second);
  fSecond.aim(1);
  invalidate(all());
  wakeUp();
}
void Layer::closeList() {
  if (!fListOn) return;
  invalidate(all());
  fListOn = false;
  fRow = ListBox::kNone;
  fRun = 0;
}
void Layer::pointRow(int row) {
  if (!fListOn || row == fRow) return;
  for (int i : {fRow, row}) {
    if (i >= 0) invalidate(fBox.row(i).makeOutset(4, 4));
    if (i == ListBox::kClear) invalidate(fBox.clear());
  }
  fRow = row;
}
void Layer::renewList(List l) {
  if (!fListOn) return;
  fBox.list = std::move(l);  // the same rows, others lit: nothing moves under the hand
  invalidate(fBox.r.makeOutset(2, 2));
  renew();
}
bool Layer::wheel(float dy) {
  if (!fListOn || fBox.most <= 0) return false;
  const float to = std::clamp(fBox.scroll - dy, 0.f, fBox.most);
  if (to == fBox.scroll) return true;
  fBox.scroll = to;
  invalidate(fBox.r);
  return true;
}
void Layer::edgeRun(float speed) {
  if (!fListOn || (speed < 0 ? fBox.scroll <= 0 : fBox.scroll >= fBox.most)) speed = 0;
  if (speed == fRun) return;
  if (fRun == 0) fRunAt = -1;
  fRun = speed;
  if (speed != 0) wakeUp();
}

void Layer::renew() {
  fB.refresh(A);
  for (int i = 0; i < (int)fB.L.spots.size(); ++i) invalidate(fB.area(i));
  invalidate(fB.captionArea(fRoom).makeOutset(2, 2));
  if (fSlide >= 0) invalidate(slideArea());
}

SkRect Layer::slideArea() const {
  const Style& S = style();
  const SkRect from = fB.L.spots[(size_t)std::max(0, fSlide)].r;
  const bool l = from.right() + S.listGap + S.slideW > fRoom.width() - 8;
  const float y = std::clamp(from.centerY() - S.slideH / 2, 8.f, std::max(8.f, fRoom.height() - 8 - S.slideH));
  return SkRect::MakeXYWH(l ? from.left() - S.listGap - S.slideW : from.right() + S.listGap, y, S.slideW, S.slideH);
}
void Layer::slide(int slot, bool on) {
  if (fSlide >= 0) invalidate(slideArea());
  fSlide = on ? slot : -1;
  if (fSlide < 0) return;
  point(slot);
  invalidate(slideArea());
}
void Layer::paintSlide(SkCanvas* c, const Ctx& x) const {
  const ui::Theme& th = x.th;
  const Face& f = fB.faces[(size_t)fSlide];
  const SkRect r = slideArea();
  panel(c, x, r, ui::cardCorner(6));
  const SkRect w = SkRect::MakeLTRB(r.centerX() - 5, r.top() + 12, r.centerX() + 5, r.bottom() - 28);
  c->drawRRect(box(w, ui::markCorner(2)), fillP(th.well));
  if (f.level >= 0) {
    const float y = w.bottom() - w.height() * f.level;
    c->drawRect(SkRect::MakeLTRB(w.left(), y, w.right(), w.bottom()), fillP(th.accentFill));
    c->drawRect(SkRect::MakeLTRB(w.left() - 6, y - 1.5f, w.right() + 6, y + 1.5f), fillP(th.ink));
  } else {
    tri(c, {r.centerX() - 6, w.top() + 10}, {r.centerX(), w.top() + 2}, {r.centerX() + 6, w.top() + 10}, th.ink);
    tri(c, {r.centerX() - 6, w.bottom() - 10}, {r.centerX(), w.bottom() - 2}, {r.centerX() + 6, w.bottom() - 10}, th.ink);
  }
  const std::string v = fitted(x.text, f.value, 11, r.width() - 6);
  textAt(c, x, v, r.centerX() - widthOf(x.text, v, 11) / 2, r.bottom() - 11, 11, th.ink);
}

void Layer::leave(int chosen, SkPoint pointer) {
  if (fLeaving) return;
  invalidate(all());
  fLeaving = true;
  fListOn = false;
  fSlide = -1;
  fRun = 0;
  fChosen = chosen;
  fTo = pointer;
  fGone.aim(1, chosen >= 0 ? style().pick : style().others);
  invalidate(all());
  wakeUp();
}

bool Layer::tick(double now) {
  if (ui::standing()) {  // no motion: everything is where it goes
    fOpen.end(); fSecond.end(); fFade.end();
    for (auto& h : fHeat) h.end();
  }
  bool on = false;
  const bool o = fOpen.step(now), f = fFade.step(now), s = fListOn && fSecond.step(now);
  if (o || f || fHeatNow.empty()) invalidate(all());
  if (s) invalidate(all());
  on = o || f || s;
  for (size_t i = 0; i < fHeat.size(); ++i) {
    const bool m = fHeat[i].step(now);
    on |= m;
    if (fHeatNow[i] == fHeat[i].at) continue;
    fHeatNow[i] = fHeat[i].at;
    invalidate(fB.area((int)i));
    if (fB.L.rings) invalidate(join(SkRect::MakeXYWH(fB.L.mid.x() - 16, fB.L.mid.y() - 16, 32, 32), fB.L.spots[i].r).makeOutset(2, 2));
  }
  if (fRun != 0 && fListOn) {
    if (fRunAt >= 0) {
      const float to = std::clamp(fBox.scroll + fRun * (float)std::min(0.05, now - fRunAt), 0.f, fBox.most);
      if (to == fBox.scroll) fRun = 0;
      fBox.scroll = to;
      invalidate(fBox.r);
    }
    fRunAt = now;
    on |= fRun != 0;
  }
  if (fLeaving) {
    const bool g = !ui::Tween::instant && !ui::standing() && fGone.step(now);
    invalidate(all());
    if (!g) { window()->closeLayer(this); return false; }
    on = true;
  }
  if (!on && fMoves) invalidate(all());  // the last picture: everything at rest
  fMoves = on;
  return on;
}

void Layer::paint(SkCanvas* c, const Ctx& x) {
  if (fB.L.spots.empty()) return;
  const Style& S = style();
  fDrawn = true;
  const float shown = std::clamp(fFade.at(x.now), 0.f, 1.f), open = std::clamp(fOpen.at, 0.f, 1.f);
  auto faded = [&](float a, const SkRect& area, const std::function<void()>& draw) {
    if (a <= 0.004f) return;
    if (a >= 0.996f) { draw(); return; }
    c->saveLayerAlphaf(&area, a);
    draw();
    c->restore();
  };
  const SkRect b = all();
  Board::Pose pose;
  pose.open = open;
  pose.hover = fHover;
  pose.heat = &fHeatNow;
  if (fLeaving) {
    const float g = std::clamp(fGone.at(x.now), 0.f, 1.f), rest = std::clamp(1 - g * (float)(S.pick / S.others), 0.f, 1.f);
    pose.but = fChosen;
    pose.hub = false;
    faded((fChosen < 0 ? 1 - g : rest) * shown, b, [&] { fB.paint(c, x, pose); });
    if (fChosen < 0) return;
    pose.but = -1;
    pose.only = fChosen;
    faded(1 - g * g, b, [&] {
      SkAutoCanvasRestore back(c, true);
      const SkPoint from = fB.L.spots[(size_t)fChosen].c();
      c->translate((fTo.x() - from.x()) * g, (fTo.y() - from.y()) * g);
      c->translate(from.x(), from.y());
      c->scale(1 - g * 0.6f, 1 - g * 0.6f);
      c->translate(-from.x(), -from.y());
      fB.paint(c, x, pose);
    });
    return;
  }
  const float second = fListOn ? std::clamp(fSecond.at, 0.f, 1.f) : 0;
  if (fListOn || fSlide >= 0) {
    const int mine = fListOn ? fBox.slot : fSlide;
    pose.but = mine;
    faded(shown * (1 - (1 - S.aside) * (fListOn ? second : 1)), b, [&] { fB.paint(c, x, pose); });
    pose.but = -1;
    pose.only = mine;
    faded(shown, b, [&] { fB.paint(c, x, pose); });
  } else {
    faded(shown, b, [&] { fB.paint(c, x, pose); fB.caption(c, x, fHover, fRoom); });
  }
  if (fSlide >= 0) paintSlide(c, x);
  if (fListOn)
    faded(second, fBox.r.makeOutset(18, 4), [&] {
      SkAutoCanvasRestore back(c, true);
      c->translate((1 - second) * (fBox.left ? 14.f : -14.f), 0);
      fBox.paint(c, x, fRow);
    });
}

}  // namespace fn::picker
