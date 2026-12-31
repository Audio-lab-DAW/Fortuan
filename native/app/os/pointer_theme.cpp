// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The pointer for other programs (os/pointer_theme.h).
#include "os/pointer_theme.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "os/system.h"

namespace fn::os {
namespace fs = std::filesystem;
namespace {
struct Shape { Cursor c; std::vector<const char*> names; };  // the first is the file, the others lead to it
const std::vector<Shape>& shapes() {
  static const std::vector<Shape> v = {
      {Cursor::Arrow, {"left_ptr", "default", "arrow", "top_left_arrow"}},
      {Cursor::Point, {"hand2", "pointer", "hand1", "pointing_hand"}},
      {Cursor::Text, {"xterm", "text", "ibeam"}},
      {Cursor::SizeH, {"sb_h_double_arrow", "ew-resize", "col-resize", "e-resize", "w-resize", "left_side", "right_side"}},
      {Cursor::SizeV, {"sb_v_double_arrow", "ns-resize", "row-resize", "n-resize", "s-resize", "top_side", "bottom_side"}},
      {Cursor::Grab, {"grab", "openhand"}},
      {Cursor::Grabbing, {"grabbing", "closedhand"}},
      {Cursor::Move, {"fleur", "move", "all-scroll"}},
      {Cursor::No, {"not-allowed", "crossed_circle", "no-drop"}},
      {Cursor::Cross, {"crosshair", "cross", "tcross"}},
      {Cursor::Copy, {"copy", "dnd-copy"}}};
  return v;
}

void put(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back((char)(v >> (8 * i))); }

// one file: the same picture in every size a program may ask for (24 = the usual one on a screen of 96 dots an inch)
std::string file(const PointerLook& l, Cursor c) {
  static const int sizes[] = {24, 32, 36, 42, 48, 63, 72, 84, 96, 126, 144};
  std::string toc, body;
  constexpr uint32_t kImage = 0xfffd0002, n = (uint32_t)std::size(sizes), from = 16 + 12 * n;  // colour: none, a number of the file
  for (const int s : sizes) {
    std::vector<uint32_t> px;
    int side = 0;
    float hx = 0, hy = 0;
    const float k = s / 24.f;
    if (!pointerPicture(l, c, k, px, side, hx, hy)) return {};
    for (const uint32_t v : {kImage, (uint32_t)s, from + (uint32_t)body.size()}) put(toc, v);
    for (const uint32_t v : {36u, kImage, (uint32_t)s, 1u, (uint32_t)side, (uint32_t)side, (uint32_t)std::lround(hx * k), (uint32_t)std::lround(hy * k), 0u}) put(body, v);
    for (const uint32_t p : px) put(body, (p & 0xff00ff00u) | ((p & 0xff) << 16) | ((p >> 16) & 0xff));
  }
  std::string out = "Xcur";
  for (const uint32_t v : {16u, 0x10000u, n}) put(out, v);
  return out + toc + body;
}
}  // namespace

std::string pointerThemeDir() {
  const char* home = std::getenv("HOME");
  return std::string(home ? home : "/tmp") + "/.icons/Fortuan";
}

bool writePointerTheme(const PointerLook& l, const std::string& dir) {
  std::error_code e;
  const fs::path to = dir, next = dir + ".new";
  fs::remove_all(next, e);
  if (l.look > 0) {
    fs::create_directories(next / "cursors", e);
    if (e) return false;
    std::ofstream(next / "index.theme") << "[Icon Theme]\nName=Fortuan\nInherits=Adwaita\n";
    for (const Shape& s : shapes()) {
      const std::string b = file(l, s.c);
      std::ofstream f(next / "cursors" / s.names[0], std::ios::binary);
      if (b.empty() || !f.write(b.data(), (std::streamsize)b.size())) return false;
      for (size_t i = 1; i < s.names.size(); ++i) fs::create_symlink(s.names[0], next / "cursors" / s.names[i], e);
    }
  }
  fs::remove_all(to, e);
  if (l.look > 0) fs::rename(next, to, e);
  return !e;
}

void usePointerTheme() { runTool({systemTool("pointer")}, false, nullptr); }

}  // namespace fn::os
