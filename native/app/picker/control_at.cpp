// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "picker/control_at.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

#include "arrange/arrange.h"
#include "arrange/mouse_tools.h"

namespace fn::picker {
using ui::View;

namespace {
bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
std::string after(const std::string& s) { const size_t c = s.find(':'); return c == std::string::npos ? "" : s.substr(c + 1); }
SkRect inWindow(const View* v, const SkRect& r) {
  const SkRect at = v->winRect();
  const float k = v->winScale();
  return SkRect::MakeXYWH(at.left() + r.left() * k, at.top() + r.top() * k, r.width() * k, r.height() * k);
}
SkRect shownPart(const View* v, SkRect r) {  // cut to what it scrolls in
  for (const View* p = v; p; p = p->parent()) if (p->clips && !r.intersect(p->winRect())) return SkRect::MakeEmpty();
  return r;
}
bool shown(const View* v) {
  for (; v; v = v->parent()) if (v->hidden() || !v->enabled()) return false;
  return true;
}
// a button, a tick box, or what says with the pointer that a click does something
bool buttonLike(const View* v) {
  const SkRect r = v->winRect();
  return !v->typing() && (v->enterPresses() || v->cursor == Cursor::Point) && r.width() >= 6 && r.height() >= 6 && r.width() <= 420 && r.height() <= 160;
}
std::string wordsOf(const View* v) {
  std::string s = v->describe();
  if (s.empty()) s = v->tip.substr(0, v->tip.find_first_of(":.|\n"));
  std::erase_if(s, [](char c) { return c == '|' || c == '\n'; });
  if (s.size() > 60) { s.resize(60); while (!s.empty() && ((unsigned char)s.back() & 0xc0) == 0x80) s.pop_back(); if (!s.empty() && ((unsigned char)s.back() & 0x80)) s.pop_back(); }
  return s;
}
const View* topOf(const View* v) { while (v->parent()) v = v->parent(); return v; }
std::string layerName(ui::Window& w, const View* top) {
  if (top == w.root()) return "main";
  std::string s = !top->winId.empty() ? top->winId : top->describe();
  std::erase(s, '|');
  return s.empty() ? "window" : s;
}
bool walk(View* v, const std::function<bool(View*)>& f) {  // true = found
  if (v->hidden()) return false;
  if (f(v)) return true;
  for (auto& k : v->children()) if (walk(k.get(), f)) return true;
  return false;
}
std::vector<View*> tops(ui::Window& w) {
  std::vector<View*> v = w.layers();
  std::reverse(v.begin(), v.end());
  v.push_back(w.root());
  return v;
}
bool onTop(ui::Window& w, const View* v, const SkRect& r) {
  const View* h = r.isEmpty() ? nullptr : w.viewUnder({r.centerX(), r.centerY()}, nullptr);
  while (h && h != v) h = h->parent();
  return h != nullptr;
}

struct Found { View* v = nullptr; SkRect r = SkRect::MakeEmpty(); ui::Button* button = nullptr; };
Found find(const Ground& g, const std::string& id) {
  Found f;
  ui::Window& w = *g.win;
  if (starts(id, "bar:")) {
    const ui::BarControl* k = g.arr->findControl(after(id));
    if (!k || k->gone || !k->view) return f;
    f.button = k->button;
    f.v = k->view;
    f.r = k->view->winRect();
    if (f.button ? !f.button->enabled() : !shown(f.v) || !onTop(w, f.v, f.r)) f.v = nullptr;
    return f;
  }
  if (starts(id, "spot:")) {
    const std::string want = after(id);
    for (View* top : tops(w))
      if (walk(top, [&](View* v) {
            std::vector<View::ActionSpot> all;
            v->actionSpots(all);
            for (const auto& s : all)
              if (s.id == want)
                if (const SkRect r = shownPart(v, inWindow(v, s.r)); onTop(w, v, r)) { f.v = v; f.r = r; return true; }
            return false;
          })) return f;
    return f;
  }
  if (!starts(id, "ui:")) return f;
  const std::string all = after(id);
  const size_t a = all.find('|'), b = all.rfind('|');
  if (a == std::string::npos || a == b) return f;
  const std::string layer = all.substr(0, a), words = all.substr(a + 1, b - a - 1);
  const int number = std::atoi(all.c_str() + b + 1);
  for (View* top : tops(w)) {
    if (layerName(w, top) != layer) continue;
    int n = 0;
    walk(top, [&](View* v) {
      if (!buttonLike(v) || wordsOf(v) != words || n++ != number) return false;
      if (const SkRect r = shownPart(v, v->winRect()); shown(v) && onTop(w, v, r)) { f.v = v; f.r = r; }
      return true;
    });
    if (f.v) return f;
  }
  return f;
}
}  // namespace

Control controlAt(const Ground& g, SkPoint p, const View* skip) {
  ui::Window& w = *g.win;
  View* const hit = w.viewUnder(p, skip);
  if (!hit) return {};
  for (View* v = hit; v; v = v->parent()) {
    std::vector<View::ActionSpot> all;
    v->actionSpots(all);
    const SkPoint l = v->toLocal(p);
    for (const auto& s : all) if (s.r.contains(l.x(), l.y())) return {starts(s.id, "track:") ? s.id : "spot:" + s.id, s.name, shownPart(v, inWindow(v, s.r))};
  }
  auto command = [&](const std::string& id, const View* v) -> Control {
    const frame::CommandDef* c = id.empty() ? nullptr : g.cmds->find(id);
    if (!c) return {};
    std::string name = c->title;
    if (const size_t dot = name.find("…"); dot != std::string::npos) name.resize(dot);
    return {"cmd:" + id, name, shownPart(v, v->winRect())};
  };
  for (View* v = hit; v; v = v->parent()) if (Control c = command(v->cmd, v)) return c;
  if (const ui::BarControl* k = g.arr->findControl(g.arr->controlAt(hit)); k && k->view) {
    if (Control c = command(k->id, k->view)) { c.name = k->name; return c; }
    return {"bar:" + k->id, k->name, k->view->winRect()};
  }
  for (View* v = hit; v; v = v->parent()) {
    std::vector<View::KnobSpot> all;
    v->knobSpots(all);
    const SkPoint l = v->toLocal(p);
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
      if (!it->r.contains(l.x(), l.y())) continue;
      const ctl::CParam k = g.model->param(it->pid);
      if (k.valid()) return {"knob:" + it->pid, k.name, shownPart(v, inWindow(v, it->r))};
    }
  }
  for (View* v = hit; v; v = v->parent()) {
    if (!buttonLike(v)) continue;
    const std::string words = wordsOf(v);
    if (words.empty()) return {};
    View* const top = const_cast<View*>(topOf(v));
    int n = 0;
    walk(top, [&](View* k) { if (k == v) return true; n += buttonLike(k) && wordsOf(k) == words; return false; });
    return {"ui:" + layerName(w, top) + "|" + words + "|" + std::to_string(n), words, shownPart(v, v->winRect())};
  }
  return {};
}

bool pressable(const Ground& g, const std::string& id) { return find(g, id).v != nullptr; }

bool press(const Ground& g, const std::string& id) {
  const Found f = find(g, id);
  if (!f.v) return false;
  if (f.button) {  // also when its bar has no room for it now
    KeyEvent e;
    e.down = true;
    e.key = Key::Enter;
    return f.button->key(e);
  }
  ui::Window& w = *g.win;
  const SkPoint was = w.pointerPos();
  const float z = w.zoom();
  auto send = [&](PointerEvent::Kind kind, SkPoint p) {
    PointerEvent e;
    e.kind = kind;
    e.x = p.x() * z;
    e.y = p.y() * z;
    e.button = 0;
    e.clicks = 1;
    w.pointer(e);
  };
  const SkPoint c{f.r.centerX(), f.r.centerY()};
  send(PointerEvent::Move, c);
  send(PointerEvent::Down, c);
  send(PointerEvent::Up, c);
  send(PointerEvent::Move, was);
  return true;
}

}  // namespace fn::picker
