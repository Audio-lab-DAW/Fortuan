// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the moving picture of the setup (stage.h). Each question draws a small Fortuan with its parts named;
// p goes from 0 (the answer shown before) to 1 (this one), so what differs is seen moving.
#include "mice/hands.h"
#include "mice/mice.h"
#include "setup/stage.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "arrange/mouse_tools.h"
#include "core/app_core.h"
#include "core/safe_text.h"
#include "core/text.h"
#include "core/ui/menu_icons.h"
#include "frame/settings_look.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"

namespace fn::setup {

using namespace fn::ui;

namespace {
SkPaint fill(SkColor c) { SkPaint p; p.setAntiAlias(true); p.setColor(c); return p; }
SkPaint line(SkColor c, float w) { SkPaint p = fill(c); p.setStyle(SkPaint::kStroke_Style); p.setStrokeWidth(w); p.setStrokeCap(SkPaint::kRound_Cap); return p; }
float mix(float a, float b, float p) { return a + (b - a) * p; }
SkRect mix(const SkRect& a, const SkRect& b, float p) { return SkRect::MakeLTRB(mix(a.left(), b.left(), p), mix(a.top(), b.top(), p), mix(a.right(), b.right(), p), mix(a.bottom(), b.bottom(), p)); }

struct Pen {
  SkCanvas* c;
  const Ctx& x;
  void text(const std::string& s, float cx, float y, SkColor col, float size = 11, int weight = 400) const {
    const SkFont f = x.text.inter(weight, size);
    utf8::draw(c, s, cx - utf8::width(f, s) / 2, y, f, fill(col));
  }
  void box(const SkRect& r, SkColor col, float round = 3) const { c->drawRRect(SkRRect::MakeRectXY(r, round, round), fill(col)); }
  void glyph(const char* name, float cx, float cy, SkColor col, float size = 16) const { drawGlyph(c, glyphNamed(name), {cx, cy}, col, size); }
  void tool(ArrangeScreen::Tool t, float cx, float cy, float size) const { drawToolIcon(c, t, SkRect::MakeXYWH(cx - size / 2, cy - size / 2, size, size), x.th.ink); }
  void pointer(float px, float py) const {
    SkPathBuilder b;
    b.moveTo(px, py).lineTo(px, py + 15).lineTo(px + 4, py + 11.5f).lineTo(px + 7, py + 17).lineTo(px + 9.5f, py + 15.5f).lineTo(px + 6.8f, py + 10.3f).lineTo(px + 11.5f, py + 10).close();
    SkPath path = b.detach();
    c->drawPath(path, fill(SK_ColorWHITE));  // colour: a mouse pointer is white with a black edge
    c->drawPath(path, line(SK_ColorBLACK, 1));  // colour: the pointer's edge
  }
};

// ---- where the parts stand: the song with its track headers, the devices, the transport bar and the map
struct Lay { SkRect heads, song, devices, bar, map; };
Lay layOf(const std::string& v, const SkRect& r) {
  const char* order = v == "maptop" ? "map,arr,fx,tr" : v == "live" ? "tr,map,arr,fx" : v == "cubase" ? "tr,arr,fx,map" : v == "focus" ? "arr,tr,map,fx" : "arr,fx,tr,map";
  Lay L;
  float y = r.top();
  const std::string o = order;
  const float room = r.height() - 6;
  for (size_t a = 0; a < o.size(); a = o.find(',', a) == std::string::npos ? o.size() : o.find(',', a) + 1) {
    const std::string part = o.substr(a, o.find(',', a) == std::string::npos ? std::string::npos : o.find(',', a) - a);
    const float h = room * (part == "arr" ? (v == "focus" ? .6f : .46f) : part == "fx" ? (v == "focus" ? .1f : .24f) : part == "tr" ? .13f : .17f);
    const SkRect row = SkRect::MakeXYWH(r.left(), y, r.width(), h);
    if (part == "arr") {
      const float hw = r.width() * .24f;
      const bool right = v == "right";
      L.heads = SkRect::MakeXYWH(right ? row.right() - hw : row.left(), y, hw, h);
      L.song = SkRect::MakeXYWH(right ? row.left() : row.left() + hw + 2, y, row.width() - hw - 2, h);
    } else (part == "fx" ? L.devices : part == "tr" ? L.bar : L.map) = row;
    y += h + 2;
  }
  return L;
}

void layout(const Pen& g, const std::string& from, const std::string& to, float p, const SkRect& r) {
  const Theme& t = g.x.th;
  const Lay a = layOf(from, r), b = layOf(to, r);
  auto part = [&](const SkRect& s, SkColor col, const char* name) {
    g.box(s, col);
    g.text(name, s.centerX(), s.centerY() + 4, t.ink, 11, 600);
  };
  part(mix(a.song, b.song, p), withAlpha(t.ink, .08f), "Song");
  part(mix(a.heads, b.heads, p), withAlpha(t.accent, .45f), "Tracks");
  part(mix(a.devices, b.devices, p), withAlpha(t.ok, .35f), "Devices");
  part(mix(a.bar, b.bar, p), withAlpha(t.warn, .35f), "Play bar");
  part(mix(a.map, b.map, p), withAlpha(t.ink, .18f), "Map");
}

// ---- one track header, large, every control named
struct Ctl { const char *mark, *name; int from; };  // from: the smallest set that shows it (0 Few .. 3 All)
void header(const Pen& g, const std::string& from, const std::string& to, float p, const SkRect& r) {
  const Theme& t = g.x.th;
  auto level = [](const std::string& v) { return v == "min" ? 0 : v == "mix" ? 2 : v == "all" ? 3 : 1; };
  static const Ctl kAll[] = {{"M", "Mute", 0}, {"S", "Solo", 0}, {"R", "Record", 1}, {"e", "Edit", 1}, {"A", "Automation", 1},
                             {"In", "Monitor", 1}, {"Out", "Output", 2}, {"Snd", "Sends", 2}, {"FX", "Bypass", 3}, {"\xC3\x98", "Phase", 3}};
  const int a = level(from), b = level(to);
  const SkRect head = SkRect::MakeXYWH(r.left() + 6, r.top() + 10, r.width() - 12, 62);
  g.box(head, withAlpha(t.accent, .22f));
  g.text("Bass", head.left() + 30, head.top() + 22, t.ink, 13, 600);
  g.text("Name", head.left() + 30, head.bottom() + 14, t.mut, 10);
  const SkRect vol = SkRect::MakeXYWH(head.left() + 8, head.top() + 34, 110, 16);
  g.box(vol, withAlpha(t.ink, .14f));
  g.box(SkRect::MakeXYWH(vol.left(), vol.top(), 74, 16), withAlpha(t.ok, .8f));
  g.text("Volume", vol.centerX() + 10, head.bottom() + 14, t.mut, 10);
  // the other controls stand in a row, each with its name under it; a new one grows in, a dropped one shrinks away
  float at = head.left() + 134;
  const float step = std::min(44.f, (head.right() - at) / 10.4f);
  int n = 0;
  for (const Ctl& k : kAll) {
    const float show = mix(k.from <= a ? 1.f : 0.f, k.from <= b ? 1.f : 0.f, p);
    if (show <= .01f) continue;
    const float cx = at + step * show / 2, cy = head.top() + 30, s = 13 * show;
    g.box(SkRect::MakeLTRB(cx - s, cy - s, cx + s, cy + s), withAlpha(k.from == 0 ? t.warn : t.ink, .22f * show));
    g.text(k.mark, cx, cy + 4, withAlpha(t.ink, show), 12, 600);
    g.text(k.name, cx, head.bottom() + 14 + (n % 2) * 13, withAlpha(t.lab, show), 10);
    at += step * show;
    ++n;
  }
  const int pan = mix(a >= 1 ? 1.f : 0.f, b >= 1 ? 1.f : 0.f, p) > .5f;
  if (pan) {
    g.c->drawCircle(head.left() + 84, head.top() + 18, 9, line(t.ink, 1.4f));
    g.c->drawLine(head.left() + 84, head.top() + 18, head.left() + 84, head.top() + 11, line(t.ink, 1.4f));
    g.text("Pan", head.left() + 108, head.top() + 22, t.mut, 10);
  }
}

void rowsOf(const Pen& g, const std::string& from, const std::string& to, float p, const SkRect& r) {
  auto high = [](const std::string& v) { return v == "dense" ? 22.f : v == "roomy" ? 46.f : 32.f; };
  const float h = mix(high(from), high(to), p);
  static const SkColor kCol[] = {0xffa8485a, 0xff4a62b0, 0xff7a55b0, 0xff4c8a5a, 0xff9a8a2c, 0xff2f8a9a};  // colour: example tracks in a small picture, the same in every theme
  g.c->save();
  g.c->clipRect(r);
  int i = 0;
  for (float y = r.top(); y < r.bottom(); y += h + 2, ++i) {
    g.box(SkRect::MakeXYWH(r.left(), y, 90, h), kCol[i % 6]);
    for (float x = r.left() + 94 + (i % 3) * 30; x < r.right() - 60; x += 118) g.box(SkRect::MakeXYWH(x, y, 96, h), withAlpha(kCol[i % 6], .6f));
  }
  g.c->restore();
}

// ---- the three ways to a tool, each its own picture
struct Tool { ArrangeScreen::Tool tool; const char* name; };
constexpr Tool kTools[] = {{ArrangeScreen::Tool::Pointer, "Pointer"}, {ArrangeScreen::Tool::Pencil, "Draw"}, {ArrangeScreen::Tool::Eraser, "Erase"},
                           {ArrangeScreen::Tool::Scissors, "Cut"}, {ArrangeScreen::Tool::Mute, "Mute"}};

void toolBar(const Pen& g, const SkRect& r, float p) {
  const Theme& t = g.x.th;
  const float w = 62, x0 = r.centerX() - w * 2.5f, y = r.top() + 34;
  g.box(SkRect::MakeXYWH(x0 - 6, y - 22, w * 5 + 12, 44), withAlpha(t.ink, .1f), 6);
  const bool clicked = p > .7f;
  for (int i = 0; i < 5; ++i) {
    const float cx = x0 + w * (i + .5f);
    if (i == (clicked ? 1 : 0)) g.box(SkRect::MakeXYWH(cx - 27, y - 18, 54, 36), t.accent, 5);
    g.tool(kTools[i].tool, cx, y, 20);
    g.text(kTools[i].name, cx, y + 38, t.lab, 11);
  }
  const float k = easeInOut(std::min(1.f, p / .7f));
  g.pointer(mix(x0 + w * 4.2f, x0 + w * 1.5f, k), mix(r.bottom() - 30, y + 4, k));
  g.text("A row of tools over the song. Click one.", r.centerX(), r.bottom() - 6, t.ink, 12, 600);
}

void toolHalf(const Pen& g, const SkRect& r, float p) {
  const Theme& t = g.x.th;
  const float cx = r.centerX(), cy = r.bottom() - 40, reach = 66 * easeOut(std::min(1.f, p / .55f));
  const float pick = std::clamp((p - .6f) / .4f, 0.f, 1.f);
  for (int i = 0; i < 5; ++i) {
    const float a = 3.14159f * (1 - (i + .5f) / 5), x = cx + std::cos(a) * reach * 1.7f, y = cy - std::sin(a) * reach;
    const bool hot = i == 1 && pick > .7f;
    g.c->drawCircle(x, y, 19, fill(hot ? t.accent : withAlpha(t.ink, .16f)));
    g.tool(kTools[i].tool, x, y, 19);
    if (p > .55f) g.text(kTools[i].name, x + (i < 2 ? -44.f : i > 2 ? 44.f : 0.f), i == 2 ? y - 25 : y + 4, t.lab, 11);
  }
  const float a = 3.14159f * (1 - 1.5f / 5), k = easeInOut(pick);
  g.pointer(mix(cx, cx + std::cos(a) * reach * 1.7f, k), mix(cy, cy - std::sin(a) * reach, k));
  g.text("Tools fan out at your pointer, then close.", r.centerX(), r.bottom() - 6, t.ink, 12, 600);
}

void toolLogic(const Pen& g, const SkRect& r, float p) {
  const Theme& t = g.x.th;
#ifdef __APPLE__
  const char* key = "\xE2\x8C\x98 Click";
#else
  const char* key = "Ctrl Click";
#endif
  const bool held = p > .5f;
  for (int i = 0; i < 2; ++i) {
    const float cx = r.centerX() + (i ? 92.f : -92.f), y = r.top() + 12;
    const bool on = (i == 1) == held;
    g.box(SkRect::MakeXYWH(cx - 70, y, 140, 82), on ? withAlpha(t.accent, .55f) : withAlpha(t.ink, .1f), 8);
    g.tool(i ? ArrangeScreen::Tool::Pencil : ArrangeScreen::Tool::Pointer, cx, y + 28, 30);
    g.text(i ? "Draw" : "Pointer", cx, y + 58, t.ink, 12, 600);
    g.text(i ? key : "Click", cx, y + 74, t.lab, 11);
  }
  g.text("Two tools: one on a click, one with the key held.", r.centerX(), r.bottom() - 6, t.ink, 12, 600);
}

// ---- where notes are written: inside the clip itself, or in a window of their own
void notesArea(const Pen& g, const SkRect& a) {
  const Theme& t = g.x.th;
  g.box(a, t.well, 2);
  for (int k = 1; k < 5; ++k) g.c->drawLine(a.left(), a.top() + a.height() * k / 5, a.right(), a.top() + a.height() * k / 5, line(withAlpha(t.ink, .08f), 1));
  static const float kN[][2] = {{.04f, .75f}, {.18f, .55f}, {.32f, .35f}, {.46f, .55f}, {.62f, .15f}, {.8f, .35f}};
  for (auto& n : kN) g.box(SkRect::MakeXYWH(a.left() + a.width() * n[0], a.top() + a.height() * n[1], a.width() * .11f, std::max(2.f, a.height() * .13f)), t.accent, 1);
}

void notes(const Pen& g, const std::string& v, float p, const SkRect& r) {
  const Theme& t = g.x.th;
  const bool window = v == "window";
  const float k = easeOut(std::clamp((p - .2f) / .8f, 0.f, 1.f));
  const SkRect clip = SkRect::MakeXYWH(r.left() + 60, r.top() + 8, 180, 30);
  const SkRect open = window ? clip : mix(clip, SkRect::MakeXYWH(clip.left(), clip.top(), r.width() - 120, r.height() - 30), k);
  g.box(open, withAlpha(t.accent, .5f), 4);
  g.text("Clip", clip.left() + 20, clip.top() + 19, t.ink, 11, 600);
  g.box(SkRect::MakeXYWH(r.left() + 6, clip.top(), 48, 30), withAlpha(t.ink, .14f));
  g.text("Track", r.left() + 30, clip.top() + 19, t.lab, 10);
  if (!window && k > .05f) notesArea(g, SkRect::MakeLTRB(open.left() + 4, open.top() + 30, open.right() - 4, open.bottom() - 4));
  if (window && k > .05f) {
    const SkRect w = mix(clip, SkRect::MakeXYWH(r.centerX() - 60, r.top() + 30, 230, 92), k);
    g.box(w.makeOutset(1.5f, 1.5f), withAlpha(t.ink, .5f), 6);
    g.box(w, t.panel2, 5);
    g.text("Note window", w.centerX(), w.top() + 13, t.ink, 11, 600);
    notesArea(g, SkRect::MakeLTRB(w.left() + 5, w.top() + 19, w.right() - 5, w.bottom() - 5));
  }
  g.pointer(mix(r.right() - 50, clip.left() + 90, std::min(1.f, p * 4)), mix(r.bottom() - 30, clip.top() + 14, std::min(1.f, p * 4)));
  g.text(window ? "Double-click a clip: notes open in a window." : "Double-click a clip: it grows, write notes inside.", r.centerX(), r.bottom() - 6, t.ink, 12, 600);
}
}  // namespace

Stage::Stage(AppCore& app) : fApp(app) { height(kHigh).shrink(0); }

void Stage::show(const std::string& item, const std::string& value) {
  if (item == fItem && value == fValue) return;
  fFrom = item == fItem ? fValue : value;
  fItem = item;
  fValue = value;
  fPlay = Glide();
  if (standing()) { fP = 1; fPlay.w.jump(1); }
  else {
    fP = 0;
    const bool story = item == "picker" || item == "noteplace";  // a little scene, not only a move
    fPlay.aim(1, story ? 1.6 : .55);
    animate();
  }
  invalidate();
}

bool Stage::tick(double now) {
  const bool on = fPlay.step(now);
  // the tween eases out; a scene has its own timing, so it gets the time itself
  fP = !on ? 1.f : (float)std::clamp((now - fPlay.w.t0) / std::max(.001, fPlay.w.dur), 0.0, 1.0);
  invalidate();
  return on;
}

void Stage::paint(SkCanvas* c, const Ctx& x) {
  const SkRect r = bounds();
  c->drawRRect(SkRRect::MakeRectXY(r, 5, 5), fill(x.th.well));
  c->save();
  c->clipRect(r);
  draw(c, x, fP);
  c->restore();
}

void Stage::draw(SkCanvas* c, const Ctx& x, float p) const {
  const Pen g{c, x};
  const SkRect r = bounds().makeInset(8, 8);
  const float e = easeInOut(p);
  if (fItem == "picker") {
    if (fValue == "half") toolHalf(g, r, p);
    else if (fValue == "logic") toolLogic(g, r, p);
    else toolBar(g, r, p);
  } else if (fItem == "noteplace") {
    notes(g, fValue, p, r);
  } else if (fItem == "layout") {
    layout(g, fFrom, fValue, e, r);
  } else if (fItem == "hdr") {
    header(g, fFrom, fValue, e, r);
  } else if (fItem == "density") {
    rowsOf(g, fFrom, fValue, e, r);
  } else if (fItem == "theme" || fItem == "keys") {
    // a small Fortuan in those colours, the one before fading away
    auto pic = [&](const std::string& v, float alpha) {
      std::string id = fItem == "keys" ? lookOf(v) : v;
      if (id.empty()) id = Theme::kDefault;
      const int saved = c->saveLayerAlphaf(nullptr, alpha);
      c->translate(r.centerX(), r.top() + (r.height() - 24) / 2);  // the picture is 48 x 28: drawn four times that
      c->scale(4.2f, 4.2f);
      frame::drawThemePic(c, Theme::load(id), SkRect::MakeXYWH(-24, -14, 48, 28));
      c->restoreToCount(saved);
    };
    if (e < 1) pic(fFrom, 1);
    pic(fValue, e);
    const std::string said = labelOf(fApp, setup::item(fItem), fValue);
    g.text(fItem == "theme" ? said : fValue == "fortuan" ? "Fortuan's own keys and look" : "Keys and look you know from " + said, r.centerX(), r.bottom() - 4, x.th.ink, 12, 600);
  } else if (fItem == "trigger" && hands::current().model) {
    // the user's own mouse or trackpad, with what opens the half circle lit on it
    const hands::Hands& h = hands::current();
    const mice::Picture m(*h.model);
    const bool key = fValue == "key";
    const SkRect box = SkRect::MakeXYWH(r.left() + 12, r.top() + 8, r.width() - 24, r.height() - 36);
    const SkRect body = key ? SkRect::MakeXYWH(box.left(), box.top(), box.width() * .7f, box.height()) : box;
    m.draw(c, body, x.th.light);
    if (key) {
      const float w = keyCapW("Q");
      c->save();
      c->translate(box.right() - w * 1.5f, box.centerY());
      c->scale(3, 3);
      drawKeyCap(c, x, "Q", SkRect::MakeXYWH(-w / 2, -7, w, 14), x.th.ink);
      c->restore();
    } else if (fValue == "middle") m.light(c, body, 2, x.th.accent, e);
    else for (int b : h.at) m.light(c, body, b, x.th.accent, e);
    const std::string said = key ? (h.padOnly() ? "Hold Q, slide on trackpad, let go." : "Hold Q, point, let go.")
                             : fValue == "middle" ? "Hold wheel button, point, let go."
                             : h.extra > 1 ? std::to_string(h.extra) + " extra buttons. " + labelOf(fApp, setup::item(fItem), fValue) + " opens it."
                                           : "Hold side button, point, let go.";
    g.text(said, r.centerX(), r.bottom() - 4, x.th.ink, 12, 600);
  } else {
    auto pic = [&](const std::string& v, float alpha, float dx) { drawPic(c, x.th, x.text, fItem, v, r.centerX() + dx, r.centerY() - 8, withAlpha(x.th.ink, alpha), 4); };
    if (e < 1) pic(fFrom, 1 - e, -40 * e);
    pic(fValue, e, 40 * (1 - e));
    g.text(labelOf(fApp, setup::item(fItem), fValue), r.centerX(), r.bottom() - 4, x.th.ink, 12, 600);
  }
}

}  // namespace fn::setup
