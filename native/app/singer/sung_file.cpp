// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/sung_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fn::singer {

bool writeSung(const std::string& path, const std::vector<float>& x, const Curve& curve) {
  float top = 0;
  for (float v : x) top = std::max(top, std::fabs(v));
  const float g = top > .97f ? .97f / top : 1;
  std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
  auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
  auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
  const uint32_t bytes = (uint32_t)x.size() * 2;
  f.write("RIFF", 4); u32(36 + bytes + 8 + (uint32_t)curve.size() * 4); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(1); u32(soulx::kRate); u32(soulx::kRate * 2); u16(2); u16(16); f.write("data", 4); u32(bytes);
  for (float v : x) u16((uint16_t)(int16_t)std::lround(v * g * 32768));  // as it is read again
  f.write("f0  ", 4); u32((uint32_t)curve.size() * 4);
  for (int c : curve) u32((uint32_t)c);
  return (bool)f;
}

bool readSung(const std::string& path, std::vector<float>* wav, Curve& curve) {
  std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
  char h[12];
  if (!f.read(h, 12) || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "WAVE", 4)) return false;
  bool sound = !wav, pitch = false;
  uint32_t n = 0;
  for (char k[4]; f.read(k, 4) && f.read((char*)&n, 4) && n < 1u << 28;) {
    if (wav && !std::memcmp(k, "data", 4)) {
      std::vector<int16_t> v(n / 2);
      if (!f.read((char*)v.data(), (std::streamsize)v.size() * 2)) return false;
      wav->resize(v.size());
      for (size_t i = 0; i < v.size(); ++i) (*wav)[i] = v[i] / 32768.f;
      sound = true;
    } else if (!std::memcmp(k, "f0  ", 4)) {
      std::vector<int32_t> v(n / 4);
      if (!f.read((char*)v.data(), (std::streamsize)v.size() * 4)) return false;
      curve.assign(v.begin(), v.end());
      pitch = true;
    } else f.seekg(n + (n & 1), std::ios::cur);
  }
  return sound && pitch;
}

}  // namespace fn::singer
