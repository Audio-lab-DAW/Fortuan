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

static SkFont fontOf(const TextKit& t, float size) { SkFont f = t.ui(); f.setSize(size); return f; }
float widthOf(const TextKit& t, const std::string& s, float size) { return utf8::width(fontOf(t, size), s); }
std::string fitted(const TextKit& t, const std::string& s, float size, float room) {
  const SkFont f = fontOf(t, size);
  if (utf8::width(f, s) <= room) return s;
  std::string k = s;
  while (!k.empty() && utf8::width(f, k + "…") > room) utf8::pop(k);
  while (!k.empty() && k.back() == ' ') k.pop_back();
  return k + "…";
}

namespace {
// there after about `response` seconds; damping 1 = never past it
ui::Spring spring(float response, float damping = 1) {
  ui::Spring s;
  const float w = 6.2831853f / response;
  s.stiff = w * w;
  s.damp = 2 * damping * w;
  return s;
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
// a wedge's box moves with its middle; what is drawn is cut out of a ring
SkPath wedgePath(SkPoint mid, float in, float out, float a0, float a1) {
  const float cut = 0.75f;  // half of the gap to the next one, the same at both ends
  const float ci = std::asin(std::min(1.f, cut / std::max(1.f, in))) * 57.29578f, co = std::asin(std::min(1.f, cut / std::max(1.f, out))) * 57.29578f;
  SkPathBuilder b;
  b.arcTo(SkRect::MakeXYWH(mid.x() - out, mid.y() - out, out * 2, out * 2), a0 + co - 90, a1 - a0 - 2 * co, true);
  b.arcTo(SkRect::MakeXYWH(mid.x() - in, mid.y() - in, in * 2, in * 2), a1 - ci - 90, a0 - a1 + 2 * ci, false);
  b.close();
  return b.detach();
}
SkPath hexPath(SkPoint c, float r) {
  SkPoint v[6];
  for (int i = 0; i < 6; ++i) v[i] = along(c, 30.f + 60.f * (float)i, r);
  return SkPath::Polygon({v, 6}, true);
}
}  // namespace

// ============================================================================================ the first picker

bool Board::named(int i) const {
  const Face& f = faces[(size_t)i];
  if (p.slots[(size_t)i].empty() || (p.shape == Shape::Compass && i < 8 && i % 2)) return false;  // between the four main ones: pictures
  // a column is read: its names stand under each other
  return p.labels == Labels::Text || p.labels == Labels::Both || !f.icon || (p.labels == Labels::Mix && (!f.clear || p.shape == Shape::Column));
}

Board::Board(const Picker& pick, Actions& a, const ui::Theme&, const TextKit& text, SkPoint at, SkSize room) : p(pick), fRoom(room) {
  const Style& S = style();
  for (const Slot& s : p.slots) { faces.push_back(a.face(s)); kinds.push_back(a.kind(s)); }
  const bool joined = p.look == Look::Joined, column = p.shape == Shape::Column;
  const bool cells = column || p.shape == Shape::Grid || p.shape == Shape::Row || p.shape == Shape::Honey;
  std::vector<SkSize> sizes;
  for (int i = 0; i < (int)p.slots.size(); ++i) {
    const Face& f = faces[(size_t)i];
    const bool pic = f.icon && p.labels != Labels::Text, least = p.shape == Shape::Compass && i < 8 && i % 2;
    const float w = named(i) ? std::min(S.mostText, std::ceil(widthOf(text, f.text, S.text))) : 0;
    SkSize z{S.side, S.side};
    if (column) z = {named(i) ? std::max(S.side, (pic ? S.icon + 16 : 10) + w + 14) : S.side, S.low};
    else if (least) z = joined ? SkSize{S.icon + 10, S.icon + 10} : SkSize{S.side * S.compass, S.side * S.compass};
    else if (named(i) && !pic) z = {std::max(S.side, w + 14), S.low};
    else if (named(i)) z = {std::max(S.side, w + 8), S.side};
    // a wedge holds what stands on it, not a box
    if (joined && !cells && !least) z = !named(i) ? SkSize{S.icon + 14, S.icon + 14} : pic ? SkSize{w + 4, S.icon + S.text + 10} : SkSize{w + 10, S.low - 4};
    sizes.push_back(z);
  }
  Metrics m = S.place;
  m.joined = joined;
  L = layOut(p.shape, sizes, at, room, p.size, m);
  refresh(a, text);
}

void Board::refresh(Actions& a, const TextKit& text) {
  const Style& S = style();
  faces.clear();
  kinds.clear();
  tags.clear();
  for (const Slot& s : p.slots) { faces.push_back(a.face(s)); kinds.push_back(a.kind(s)); }
  for (int i = 0; i < (int)L.spots.size(); ++i) {
    const Face& f = faces[(size_t)i];
    if (named(i) && f.value.empty() && widthOf(text, f.text, S.text) <= S.mostText) { tags.push_back(SkRect::MakeEmpty()); continue; }  // it says it itself
    float w = widthOf(text, p.slots[(size_t)i].empty() ? "Empty" : f.text, S.tagText);
    if (!f.value.empty()) w += 7 + widthOf(text, f.value, S.tagText);
    if (!f.key.empty()) w += 9 + widthOf(text, f.key, S.tagText);
    tags.push_back(beside(i, {std::ceil(std::min(w, 240.f)) + 2 * S.tagPad, S.tagH}, S.tagGap));
  }
}

SkRect Board::beside(int i, SkSize z, float gap, const SkRect& without) const {
  const float w = z.width(), h = z.height();
  const SkPoint from = L.spots[(size_t)i].c();
  SkPoint way = from - L.mid;
  if (p.shape == Shape::Column) way = {1, 0};
  if (p.shape == Shape::Row) way = {0, -1};
  if (!way.normalize()) way = {0, -1};
  auto at = [&](SkPoint c) { return SkRect::MakeXYWH(std::round(c.x() - w / 2), std::round(c.y() - h / 2), w, h); };
  auto kept = [&](SkRect r) {
    r.offset(std::max(0.f, 4 - r.left()) + std::min(0.f, fRoom.width() - 4 - r.right()), std::max(0.f, 4 - r.top()) + std::min(0.f, fRoom.height() - 4 - r.bottom()));
    return r;
  };
  auto over = [&](const SkRect& r) {
    const SkRect wide = r.makeOutset(gap, gap);
    if (SkRect::Intersects(wide, without)) return true;
    for (int k = 0; k < (int)L.spots.size(); ++k) {
      const Spot& s = L.spots[(size_t)k];
      if (SkRect::Intersects(wide, L.wedges ? s.r : L.area(k))) return true;
      if (!L.wedges) continue;
      const int down = h > 30 ? 3 : 1;  // points of the box that are looked at, from the middle to its edge
      for (int u = -4; u <= 4; ++u)
        for (int v = -down; v <= down; ++v) {
          const SkPoint q{r.centerX() + (float)u * w / 8, r.centerY() + (float)v * h / (2.f * (float)down)};
          const float d = SkPoint::Distance(q, L.mid);
          if (d > s.r0 - gap && d < s.r1 + gap && std::fabs(turned(bearing(L.mid, q) - s.a)) <= (s.a1 - s.a0) / 2 + 3) return true;
        }
    }
    return false;
  };
  SkRect r = at(from);
  for (float t = 0; t < 700 && over(r); t += 3) {
    r = at(from + way * t);
    if (SkRect::Intersects(r.makeOutset(gap, gap), without)) break;  // never on the far side of it
  }
  r = kept(r);
  if (!over(r)) return r;
  const SkRect b = L.bounds();
  const float dy = h / 2 + gap + 1, dx = w / 2 + gap + 1;
  float best = 1e9f;  // the free place beside the picker that is closest to the slot
  for (const SkPoint& q : {SkPoint{from.x(), b.top() - dy}, SkPoint{from.x(), b.bottom() + dy}, SkPoint{b.right() + dx, from.y()}, SkPoint{b.left() - dx, from.y()}, SkPoint{L.mid.x(), b.top() - dy}, SkPoint{L.mid.x(), b.bottom() + dy}})
    if (const SkRect k = kept(at(q)); !over(k))
      if (const float d = SkPoint::Distance({k.centerX(), k.centerY()}, from); d < best) { best = d; r = k; }
  return r;
}

void Board::slot(SkCanvas* c, const Ctx& x, int i, const Pose& pose, float heat) const {
  const Style& S = style();
  const ui::Theme& th = x.th;
  const Face& f = faces[(size_t)i];
  const Spot& s = L.spots[(size_t)i];
  const bool empty = p.slots[(size_t)i].empty(), column = p.shape == Shape::Column;
  const bool tool = p.slots[(size_t)i].id.rfind("tool:", 0) == 0, mine = f.on && tool;  // the tool in the hand; a switch has a lamp
  const float o = pose.open, k = L.scale, way = S.from + (1 - S.from) * o, z = S.scaleFrom + (1 - S.scaleFrom) * o;
  SkAutoCanvasRestore back(c, true);
  const SkPoint at = L.mid + (s.c() - L.mid) * way;
  const SkRect r = SkRect::MakeXYWH(-s.r.width() / 2 / k, -s.r.height() / 2 / k, s.r.width() / k, s.r.height() / k);
  const bool worked = pose.sel == i;
  const SkColor plain = blend(th.strip | 0xff000000, th.ink, mine ? S.held : 0.f), edge = th.btnEdge;
  const SkColor ground = empty ? withAlpha(blend(plain, th.accentFill, heat * 0.5f), 0.5f + 0.4f * heat) : blend(plain, th.accentFill, heat);
  auto shape = [&](const SkPath& path) {
    if (!empty) {
      SkPaint e = lineP(edge, 2);
      e.setAntiAlias(true);
      c->drawPath(path, e);
    }
    c->drawPath(path, fillP(ground));
    if (!worked) return;
    SkAutoCanvasRestore in(c, true);
    c->clipPath(path, true);
    SkPaint e = lineP(th.accent, 4);  // its inner half is seen
    e.setAntiAlias(true);
    c->drawPath(path, e);
  };
  if (L.wedges) shape(wedgePath(L.mid, std::max(4.f, s.r0 * way), s.r1 * way, s.a0, s.a1));
  else if (L.hex > 0) shape(hexPath(at, (L.hex - (p.look == Look::Joined ? 0.f : 1.5f)) * z));
  c->translate(at.x(), at.y());
  c->scale(k * z, k * z);
  if (!L.rings || !L.wedges) if (L.hex <= 0) {
    const float corner = ui::ctlCorner(p.look == Look::Joined ? 1.f : S.corner);
    if (!empty) c->drawRRect(box(r.makeOutset(1, 1), corner > 0 ? corner + 1 : 0), fillP(edge));
    c->drawRRect(box(r, corner), fillP(ground));
    if (worked) line(c, box(r, corner), th.accent, 2);
  }
  if (empty) {
    SkPaint q = lineP(blend(th.mut, th.onAccent, heat), 1.4f);
    q.setAntiAlias(true);
    c->drawLine(-5, 0, 5, 0, q);
    c->drawLine(0, -5, 0, 5, q);
    return;
  }
  const SkColor lamp = lampOf(th, f.lit);
  const SkColor own = f.dim ? th.dis : f.on && !tool ? lamp : f.family == ui::Family::Plain ? th.ink : ui::familyColor(th, f.family);
  const SkColor lit = f.dim ? withAlpha(th.onAccent, 0.55f) : th.onAccent;
  const SkColor pic = blend(own, lit, heat), ink = blend(f.dim ? th.dis : mine ? th.ink : th.lab, lit, heat);
  const bool words = named(i), picture = f.icon && p.labels != Labels::Text;
  if (column) {
    float tx = r.left() + 10;
    if (picture) {
      const float l = words ? r.left() + 9 : -S.icon / 2;
      f.icon(c, SkRect::MakeXYWH(l, -S.icon / 2, S.icon, S.icon), pic);
      tx = r.left() + S.icon + 16;
    }
    if (words) textAt(c, x, fitted(x.text, f.text, S.text, S.mostText), tx, S.text * 0.36f, S.text, blend(f.dim ? th.dis : th.ink, lit, heat));
  } else {
    const float w = p.shape == Shape::Compass && i < 8 && i % 2 ? std::round(S.icon * 0.86f) : S.icon;
    const float top = -(S.icon + 2 + S.text) / 2 - 1;
    if (picture) f.icon(c, SkRect::MakeXYWH(-w / 2, words ? top : -w / 2, w, w), pic);
    if (words) {
      const std::string t = fitted(x.text, f.text, S.text, S.mostText);
      textAt(c, x, t, -widthOf(x.text, t, S.text) / 2, picture ? top + S.icon + 2 + S.text * 0.9f : S.text * 0.36f, S.text, picture ? ink : blend(f.dim ? th.dis : th.ink, lit, heat));
    }
  }
  if (!pose.marks) return;
  // the marks: a lamp = on, a corner = opens more, two arrows = pulled up and down. In a wedge they stand at its content
  const SkRect m = L.wedges ? r.makeOutset(3, 3) : L.hex > 0 ? r.makeOutset(0, 1) : r;
  if (f.on && !tool) c->drawRect(column ? SkRect::MakeXYWH(m.right() - 9, -5, 2, 10) : SkRect::MakeXYWH(-5, m.bottom() - 5, 10, 2), fillP(blend(lamp, lit, heat)));
  const SkColor sign = blend(th.mut, lit, heat);
  const float e = S.mark, cx = m.right() - 4, cy = m.bottom() - 4;
  if (kinds[(size_t)i] == Kind::More || kinds[(size_t)i] == Kind::Other) tri(c, {cx, cy - e}, {cx, cy}, {cx - e, cy}, sign);
  if (kinds[(size_t)i] == Kind::Slide) {
    const float mx = cx - 2.5f, my = column ? 0 : m.top() + 10;
    tri(c, {mx - 3, my - 1}, {mx, my - 4.5f}, {mx + 3, my - 1}, sign);
    tri(c, {mx - 3, my + 1}, {mx, my + 4.5f}, {mx + 3, my + 1}, sign);
  }
}

void Board::paint(SkCanvas* c, const Ctx& x, const Pose& pose) const {
  const auto heat = [&](int i) { return pose.heat ? (*pose.heat)[(size_t)i] : i == pose.hover ? 1.f : 0.f; };
  for (int turn = 0; turn < 2; ++turn)  // the pointed one last: its edge is whole
    for (int i = 0; i < (int)L.spots.size(); ++i)
      if ((heat(i) > 0.01f) == (turn == 1) && (pose.only < 0 || pose.only == i) && pose.but != i) slot(c, x, i, pose, heat(i));
  if (pose.hub && pose.only < 0) c->drawCircle(L.mid, 2, fillP(withAlpha(x.th.lab, std::clamp((pose.open - 0.3f) * 2, 0.f, 1.f))));
}

void Board::tag(SkCanvas* c, const Ctx& x, int i) const {
  const SkRect r = tagRect(i);
  if (r.isEmpty()) return;
  const Style& S = style();
  const Face& f = faces[(size_t)i];
  const bool empty = p.slots[(size_t)i].empty();
  c->drawRRect(box(r, ui::ctlCorner(2)), fillP(x.th.tip | 0xff000000));
  line(c, box(r, ui::ctlCorner(2)), x.th.tipEdge);
  const float y = r.centerY() + S.tagText * 0.36f;
  float at = r.left() + S.tagPad;
  const float most = r.width() - 2 * S.tagPad - (f.value.empty() ? 0 : 7 + widthOf(x.text, f.value, S.tagText)) - (f.key.empty() ? 0 : 9 + widthOf(x.text, f.key, S.tagText));
  const std::string name = fitted(x.text, empty ? "Empty" : f.text, S.tagText, std::max(20.f, most + 1));
  textAt(c, x, name, at, y, S.tagText, f.dim || empty ? withAlpha(x.th.tipInk, 0.55f) : x.th.tipInk);
  at += widthOf(x.text, name, S.tagText);
  if (!f.value.empty()) { textAt(c, x, f.value, at + 7, y, S.tagText, withAlpha(x.th.tipInk, 0.66f)); at += 7 + widthOf(x.text, f.value, S.tagText); }
  if (!f.key.empty()) textAt(c, x, f.key, at + 9, y, S.tagText, withAlpha(x.th.tipInk, 0.5f));
}

void drawShape(SkCanvas* c, const SkRect& r, Shape s, bool joined, SkColor col) {
  const int n = std::max(shapeInfo(s).usual, s == Shape::Fan ? 9 : 0);
  Metrics m;
  m.joined = joined;
  const bool rows = s == Shape::Column, line_ = s == Shape::Row;
  const Layout L = layOut(s, std::vector<SkSize>((size_t)std::min(n, 12), rows ? SkSize{104, 28} : line_ ? SkSize{40, 60} : SkSize{38, 38}), {1000, 1000}, {2000, 2000}, 1, m);
  const SkRect b = L.bounds();
  const float k = std::min(r.width() / b.width(), r.height() / b.height());
  SkAutoCanvasRestore back(c, true);
  c->translate(r.centerX() - b.centerX() * k, r.centerY() - b.centerY() * k);
  c->scale(k, k);
  const float thin = joined ? 1.1f / k : 0;  // the cuts must be seen when it is this small
  for (const Spot& q : L.spots) {
    if (L.wedges) {
      const float cut = std::min(4.f, thin / std::max(1.f, q.r0) * 57.3f / 2);
      c->drawPath(wedgePath(L.mid, q.r0 + thin / 2, q.r1 - thin / 2, q.a0 + cut, q.a1 - cut), fillP(col));
    } else if (L.hex > 0) c->drawPath(hexPath(q.c(), L.hex - thin / 2 - (joined ? 0 : 1.5f)), fillP(col));
    else c->drawRRect(box(q.r.makeInset(thin / 2, thin / 2), 2), fillP(col));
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
  fOpen = spring(S.open, S.openDamp);
  fSecond = spring(S.second);
  fHeat.assign(p.slots.size(), spring(S.light));
  fHeatNow.assign(p.slots.size(), 0.f);
  fOpen.aim(1);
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
  SkRect r = fB.L.bounds().makeOutset(8, 8);
  r.join(SkRect::MakeXYWH(fB.L.mid.x() - 4, fB.L.mid.y() - 4, 8, 8));
  if (fHover >= 0) r.join(fB.tagRect(fHover).makeOutset(2, 2));
  if (fListOn) r.join(fBox.r.makeOutset(18, 6));
  if (fSlide >= 0) r.join(slideArea());
  if (fLeaving && fChosen >= 0) r.join(SkRect::MakeXYWH(fTo.x() - 60, fTo.y() - 40, 120, 80));
  return r;
}

void Layer::point(int slot) {
  if (slot == fHover) return;
  for (int i : {fHover, slot})
    if (i >= 0) {
      fHeat[(size_t)i].aim(i == slot ? 1.f : 0.f);
      invalidate(fB.area(i));
      if (!fB.tagRect(i).isEmpty()) invalidate(fB.tagRect(i).makeOutset(2, 2));
    }
  fHover = slot;
  wakeUp();
}

void Layer::openList(int slot, List l, SkPoint pointer) {
  point(slot);
  // beside the slot; a hand that is far out on the slot's direction gets it where it is
  SkRect from = fB.L.area(slot);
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
  if (fHover >= 0) invalidate(fB.tagRect(fHover).makeOutset(2, 2));
  fB.refresh(A, window()->text());
  for (int i = 0; i < (int)fB.L.spots.size(); ++i) invalidate(fB.area(i));
  if (fHover >= 0) invalidate(fB.tagRect(fHover).makeOutset(2, 2));
  if (fSlide >= 0) invalidate(slideArea());
}

SkRect Layer::slideArea() const {
  const Style& S = style();
  const SkRect from = fB.L.area(std::max(0, fSlide));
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
  fGone.aim(1, chosen >= 0 ? style().pick : style().gone);
  invalidate(all());
  wakeUp();
}

bool Layer::tick(double now) {
  if (ui::standing()) {  // no motion: everything is where it goes
    fOpen.end(); fSecond.end();
    for (auto& h : fHeat) h.end();
  }
  bool on = false;
  const bool o = fOpen.step(now), s = fListOn && fSecond.step(now);
  on = o || s;
  if (on) invalidate(all());
  for (size_t i = 0; i < fHeat.size(); ++i) {
    const bool m = fHeat[i].step(now);
    on |= m;
    if (fHeatNow[i] == fHeat[i].at) continue;
    fHeatNow[i] = fHeat[i].at;
    invalidate(fB.area((int)i));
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
  const float open = std::clamp(fOpen.at, 0.f, 1.1f), shown = std::clamp(open * S.bright, 0.f, 1.f);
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
      c->scale(1 - g * (1 - S.shrink), 1 - g * (1 - S.shrink));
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
    faded(shown, b, [&] { fB.paint(c, x, pose); fB.tag(c, x, fHover); });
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
