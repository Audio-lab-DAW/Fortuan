// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: the shapes a player makes on the pads. Any pads, any grid: neighbours make one shape, and so does a pattern
// that repeats with one pad free between (on, off, on, off, on). Pads count from the bottom left, row by row. No drawing, no app.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fn::perform {

struct Shape {
  enum Kind : uint8_t { Dot, Row, Column, Diagonal, Block, Ring, Stripes, Checker, Zigzag, Corner, Cross, Free } kind = Free;
  int id = 0;
  int x = 0, y = 0, w = 1, h = 1;  // the box around it
  std::vector<int> pads;           // rising
  std::vector<int> holes;          // pads inside its outline that are not played: the first place for variations
  std::vector<int> around;         // free pads that touch it (and no other shape): the second
  std::string name() const;
};

// sound: what a pad stands for, when that is known (-1: not yet): pads that touch but play different instruments are two shapes
std::vector<Shape> shapesOf(std::vector<int> pads, int cols, int rows, const std::function<int(int pad)>& sound = {});
// the same shape keeps its number while it grows: each new shape takes the number of the old one it shares most pads with
void keepIds(const std::vector<Shape>& before, std::vector<Shape>& now, int& next);

}  // namespace fn::perform
