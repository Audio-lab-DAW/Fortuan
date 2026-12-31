// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the small drawings of the setup's options (items.h). pics.inc holds them as shapes in a box of 32 x 22, a line
// each: kind|line width|strength|colour|dashes|x y scale|path. Kinds: l line, q quiet line, a accent line, s solid, f faint
// solid, A accent solid, t text ("x y size words", in the middle of x). An empty field = the usual.
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/safe_text.h"
#include "core/text.h"
#include "core/ui/menu_icons.h"
#include "frame/settings_look.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/utils/SkParsePath.h"
#include "pianoroll/pic_look.h"
#include "setup/items.h"

namespace fn::setup {

namespace {
struct Drawing { const char *key, *shapes; };
const Drawing kDrawings[] = {
#include "setup/pics.inc"
};

struct Shape {
  char kind = 'l';
  float width = 1.2f, strength = -1;
  SkColor color = 0;       // 0 = the ink's; 1 = the ground's
  float dash[2] = {0, 0};
  SkMatrix at;
  SkPath path;
  std::string words;
  SkPoint p{0, 0};
  float size = 8;
};

float number(const std::string& s, float usual) { return s.empty() ? usual : (float)std::atof(s.c_str()); }
std::vector<float> numbers(const std::string& s) {
  std::vector<float> v;
  const char* p = s.c_str();
  for (char* end; ; p = end) {
    const float f = std::strtof(p, &end);
    if (end == p) return v;
    v.push_back(f);
  }
}

Shape read(const std::string& line) {
  std::string f[7];
  size_t a = 0;
  for (int i = 0; i < 6; ++i) { const size_t b = line.find('|', a); f[i] = line.substr(a, b - a); a = b + 1; }
  f[6] = line.substr(a);
  Shape s;
  s.kind = f[0][0];
  s.width = number(f[1], 1.2f);
  s.strength = number(f[2], -1);
  if (f[3] == "bg") s.color = 1;
  else if (f[3].size() == 3) { std::string w; for (char c : f[3]) w += std::string(2, c); s.color = 0xff000000 | (SkColor)std::strtoul(w.c_str(), nullptr, 16); }
  else if (!f[3].empty()) s.color = 0xff000000 | (SkColor)std::strtoul(f[3].c_str(), nullptr, 16);
  if (const auto d = numbers(f[4]); !d.empty()) { s.dash[0] = d[0]; s.dash[1] = d.size() > 1 ? d[1] : d[0]; }
  if (const auto t = numbers(f[5]); t.size() > 2) s.at = SkMatrix::Translate(t[0], t[1]).preScale(t[2], t[2]);
  if (s.kind == 't') {
    const auto n = numbers(f[6]);
    size_t w = 0;
    for (int i = 0; i < 3 && w != std::string::npos; ++i) w = f[6].find(' ', w + (i ? 1 : 0));
    if (n.size() > 2) { s.p = {n[0], n[1]}; s.size = n[2]; }
    if (w != std::string::npos) s.words = f[6].substr(w + 1);
  } else {
    s.path = SkParsePath::FromSVGString(f[6].c_str()).value_or(SkPath());
  }
  return s;
}

const std::vector<Shape>* shapesOf(const std::string& key) {
  static const std::unordered_map<std::string, std::vector<Shape>> all = [] {
    std::unordered_map<std::string, std::vector<Shape>> m;
    for (auto& d : kDrawings) {
      std::vector<Shape>& v = m[d.key];
      const std::string t = d.shapes;
      for (size_t a = 0; a < t.size();) {
        const size_t b = std::min(t.find('\n', a), t.size());
        v.push_back(read(t.substr(a, b - a)));
        a = b + 1;
      }
    }
    return m;
  }();
  auto it = all.find(key);
  return it == all.end() ? nullptr : &it->second;
}
const char* deviceSign(const std::string& item) { return item == "output" ? "speaker" : item == "input" ? "record" : nullptr; }
}  // namespace

bool hasPic(const std::string& item, const std::string& value) {
  return item == "theme" || item == "noteplace" || deviceSign(item) || shapesOf(item + "=" + value);
}

void drawPic(SkCanvas* c, const ui::Theme& t, const TextKit& text, const std::string& item, const std::string& value, float cx, float cy, SkColor ink, float k) {
  if (item == "theme") {
    static std::unordered_map<std::string, ui::Theme> themes;
    auto it = themes.find(value);
    if (it == themes.end()) it = themes.emplace(value, ui::Theme::load(value)).first;
    c->save();  // it is always 48 x 28
    c->translate(cx, cy);
    c->scale(.66f * k, .66f * k);
    frame::drawThemePic(c, it->second, SkRect::MakeLTRB(-24, -14, 24, 14));
    c->restore();
    return;
  }
  if (item == "noteplace") {
    if (value == "last") ui::drawGlyph(c, ui::glyphNamed("clock"), {cx, cy}, ink, 16 * k);
    else ui::notePlacePic(c, value == "clip", cx, cy, ink, 1.25f * k);
    return;
  }
  if (const char* sign = deviceSign(item)) { ui::drawGlyph(c, ui::glyphNamed(sign), {cx, cy}, ink, 16 * k); return; }
  const std::vector<Shape>* v = shapesOf(item + "=" + value);
  if (!v) return;
  c->save();
  c->translate(cx - 16 * k, cy - 11 * k);
  c->scale(k, k);
  for (const Shape& s : *v) {
    const bool accent = s.kind == 'a' || s.kind == 'A', solid = s.kind == 's' || s.kind == 'f' || s.kind == 'A';
    SkPaint p;
    p.setAntiAlias(true);
    const SkColor col = s.color == 1 ? t.panel2 : s.color ? s.color : accent ? t.accent : ink;
    p.setColor(ui::withAlpha(col, s.strength >= 0 ? s.strength : s.kind == 'f' ? .28f : s.kind == 'q' ? .42f : 1));
    if (s.kind == 't') {
      const SkFont f = text.inter(600, s.size);
      utf8::draw(c, s.words, s.p.x() - utf8::width(f, s.words) / 2, s.p.y(), f, p);
      continue;
    }
    if (!solid) {
      p.setStyle(SkPaint::kStroke_Style);
      p.setStrokeWidth(s.width);
      p.setStrokeCap(SkPaint::kRound_Cap);
      p.setStrokeJoin(SkPaint::kRound_Join);
      if (s.dash[0] > 0) p.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(s.dash, 2), 0));
    }
    c->save();
    c->concat(s.at);
    c->drawPath(s.path, p);
    c->restore();
  }
  c->restore();
}

}  // namespace fn::setup
