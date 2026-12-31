// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: the shapes on the pads (see shapes.h).
#include "perform/shapes.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace fn::perform {
namespace {

using Cells = std::vector<std::pair<int, int>>;  // x, y

struct Piece {
  Cells c;
  int x = 0, y = 0, w = 0, h = 0, sound = -1;
  void box() {
    auto [x0, x1] = std::minmax_element(c.begin(), c.end(), [](auto& a, auto& b) { return a.first < b.first; });
    auto [y0, y1] = std::minmax_element(c.begin(), c.end(), [](auto& a, auto& b) { return a.second < b.second; });
    x = x0->first; y = y0->second; w = x1->first - x + 1; h = y1->second - y + 1;
  }
  Cells form() const { Cells f = c; for (auto& [a, b] : f) { a -= x; b -= y; } std::sort(f.begin(), f.end()); return f; }
};

bool evenly(std::vector<int> v) {  // 0 2 4 6
  std::sort(v.begin(), v.end());
  for (size_t i = 2; i < v.size(); ++i) if (v[i] - v[i - 1] != v[1] - v[0]) return false;
  return true;
}

Shape::Kind kindOf(const Piece& p) {
  const int n = (int)p.c.size(), w = p.w, h = p.h;
  std::set<std::pair<int, int>> s;
  for (auto& [x, y] : p.c) s.insert({x - p.x, y - p.y});
  auto on = [&](int x, int y) { return s.count({x, y}) > 0; };
  if (n == 1) return Shape::Dot;
  if (n == w * h) return h == 1 ? Shape::Row : w == 1 ? Shape::Column : Shape::Block;
  if (w == 1 || h == 1) {
    std::vector<int> at;
    for (auto& [x, y] : s) at.push_back(x + y);
    return n > 2 && evenly(at) ? Shape::Stripes : Shape::Free;
  }
  if (w == h && n == w) {
    bool up = true, down = true;
    for (int i = 0; i < w; ++i) up &= on(i, i), down &= on(i, h - 1 - i);
    if (up || down) return Shape::Diagonal;
  }
  auto every = [&](auto want) { for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (on(x, y) != want(x, y)) return false; return true; };
  if (w > 2 && h > 2 && every([&](int x, int y) { return x == 0 || y == 0 || x == w - 1 || y == h - 1; })) return Shape::Ring;
  if ((w > 2 && every([](int x, int) { return x % 2 == 0; })) || (h > 2 && every([](int, int y) { return y % 2 == 0; }))) return Shape::Stripes;
  for (int k = 0; k < 2; ++k)
    if (every([&](int x, int y) { return (x + y) % 2 == k; })) return w == 2 || h == 2 ? Shape::Zigzag : Shape::Checker;
  if (n == w + h - 1)  // one full row and one full column
    for (int cy = 0; cy < h; ++cy)
      for (int cx = 0; cx < w; ++cx)
        if (every([&](int x, int y) { return x == cx || y == cy; }))
          return (cx == 0 || cx == w - 1) && (cy == 0 || cy == h - 1) ? Shape::Corner : Shape::Cross;
  return Shape::Free;
}

// the cells inside the outline drawn tightly round the pads (their convex hull)
Cells hullCells(const Piece& p) {
  Cells v = p.c, h;
  std::sort(v.begin(), v.end());
  auto cross = [](auto& o, auto& a, auto& b) { return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first); };
  for (int side = 0; side < 2; ++side) {
    const size_t from = h.size();
    for (auto& q : v) {
      while (h.size() >= from + 2 && cross(h[h.size() - 2], h.back(), q) <= 0) h.pop_back();
      h.push_back(q);
    }
    h.pop_back();
    std::reverse(v.begin(), v.end());
  }
  Cells in;
  for (int y = p.y; y < p.y + p.h; ++y)
    for (int x = p.x; x < p.x + p.w; ++x) {
      const std::pair<int, int> q{x, y};
      bool inside = p.w > 1 && p.h > 1;
      if (inside && h.size() > 1) for (size_t i = 0; i < h.size(); ++i) inside &= cross(h[i], h[(i + 1) % h.size()], q) >= 0;
      if (inside || p.w == 1 || p.h == 1) in.push_back(q);
    }
  return in;
}

}  // namespace

std::string Shape::name() const {
  const std::string size = std::to_string(w) + " x " + std::to_string(h);
  switch (kind) {
    case Dot: return "One pad";
    case Row: return "Row of " + std::to_string(w);
    case Column: return "Column of " + std::to_string(h);
    case Diagonal: return "Diagonal of " + std::to_string(w);
    case Block: return (w == h ? "Square " : "Block ") + size;
    case Ring: return "Ring " + size;
    case Stripes: return "Stripes " + size;
    case Checker: return "Checkers " + size;
    case Zigzag: return "Zigzag of " + std::to_string(pads.size());
    case Corner: return "Corner " + size;
    case Cross: return "Cross " + size;
    default: return "Shape of " + std::to_string(pads.size());
  }
}

std::vector<Shape> shapesOf(std::vector<int> pads, int cols, int rows, const std::function<int(int)>& sound) {
  std::vector<Shape> out;
  if (cols < 1 || rows < 1) return out;
  std::sort(pads.begin(), pads.end());
  pads.erase(std::unique(pads.begin(), pads.end()), pads.end());
  std::erase_if(pads, [&](int p) { return p < 0 || p >= cols * rows; });

  // neighbours, corners too
  std::vector<Piece> ps;
  std::set<int> left(pads.begin(), pads.end());
  while (!left.empty()) {
    Piece p;
    std::vector<int> todo{*left.begin()};
    left.erase(left.begin());
    p.sound = sound ? sound(todo[0]) : -1;
    while (!todo.empty()) {
      const int a = todo.back(), x = a % cols, y = a / cols;
      todo.pop_back();
      p.c.push_back({x, y});
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy, b = ny * cols + nx;
          if (nx < 0 || ny < 0 || nx >= cols || ny >= rows || !left.count(b)) continue;
          const int s = sound ? sound(b) : -1;
          if (s >= 0 && p.sound >= 0 && s != p.sound) continue;
          if (s >= 0) p.sound = s;
          left.erase(b);
          todo.push_back(b);
        }
    }
    p.box();
    ps.push_back(std::move(p));
  }

  // three or more of the same thin piece in a line, one free pad between: one pattern
  for (int axis = 0; axis < 2; ++axis)
    for (size_t i = 0; i < ps.size(); ++i) {
      std::vector<size_t> run{i};
      if ((axis ? ps[i].h : ps[i].w) != 1) continue;
      for (;;) {
        const Piece& a = ps[run.back()];
        const auto f = a.form();
        size_t j = 0;
        for (; j < ps.size(); ++j) {
          const Piece& b = ps[j];
          if ((axis ? b.y - a.y : b.x - a.x) == 2 && (axis ? b.x == a.x : b.y == a.y) && (a.sound < 0 || b.sound < 0 || a.sound == b.sound) && b.form() == f) break;
        }
        if (j == ps.size()) break;
        run.push_back(j);
      }
      if (run.size() < 3) continue;
      for (size_t k = 1; k < run.size(); ++k) {
        ps[i].c.insert(ps[i].c.end(), ps[run[k]].c.begin(), ps[run[k]].c.end());
        if (ps[i].sound < 0) ps[i].sound = ps[run[k]].sound;
        ps[run[k]].c.clear();
      }
      ps[i].box();
      std::erase_if(ps, [](const Piece& p) { return p.c.empty(); });
      i = (size_t)-1;  // from the start: the list has changed
    }

  const std::set<int> played(pads.begin(), pads.end());
  std::map<int, int> touched;  // a free pad -> how many shapes it touches
  for (auto& p : ps) {
    Shape s;
    s.kind = kindOf(p);
    s.x = p.x; s.y = p.y; s.w = p.w; s.h = p.h;
    for (auto& [x, y] : p.c) s.pads.push_back(y * cols + x);
    std::sort(s.pads.begin(), s.pads.end());
    for (auto& [x, y] : hullCells(p)) if (!played.count(y * cols + x)) s.holes.push_back(y * cols + x);
    std::set<int> beside;
    for (auto& [x, y] : p.c)
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy, b = ny * cols + nx;
          if (nx >= 0 && ny >= 0 && nx < cols && ny < rows && !played.count(b) && !std::count(s.holes.begin(), s.holes.end(), b)) beside.insert(b);
        }
    s.around.assign(beside.begin(), beside.end());
    for (int b : beside) ++touched[b];
    for (int b : s.holes) touched[b] += 2;
    out.push_back(std::move(s));
  }
  for (auto& s : out) std::erase_if(s.around, [&](int b) { return touched[b] > 1; });
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.pads < b.pads; });
  for (size_t i = 0; i < out.size(); ++i) out[i].id = (int)i + 1;
  return out;
}

void keepIds(const std::vector<Shape>& before, std::vector<Shape>& now, int& next) {
  struct Same { size_t n, a, b; };
  std::vector<Same> all;
  for (size_t a = 0; a < before.size(); ++a)
    for (size_t b = 0; b < now.size(); ++b) {
      std::vector<int> both;
      std::set_intersection(before[a].pads.begin(), before[a].pads.end(), now[b].pads.begin(), now[b].pads.end(), std::back_inserter(both));
      if (!both.empty()) all.push_back({both.size(), a, b});
    }
  std::stable_sort(all.begin(), all.end(), [](auto& p, auto& q) { return p.n > q.n; });
  std::vector<bool> ua(before.size()), ub(now.size());
  for (auto& s : all) if (!ua[s.a] && !ub[s.b]) { now[s.b].id = before[s.a].id; ua[s.a] = ub[s.b] = true; }
  for (size_t b = 0; b < now.size(); ++b) if (!ub[b]) now[b].id = next++;
}

}  // namespace fn::perform
