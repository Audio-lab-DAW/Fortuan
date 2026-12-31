// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see start_sound.h.
#include "frame/start_sound.h"

#include <cstdint>
#include <cstring>

#include "core/ui/resources.h"

namespace fn::frame {

bool startSound(std::vector<float>& L, std::vector<float>& R, double& rate) {
  const res::Blob* b = res::find("sound/start.wav");
  if (!b || b->size < 12 || std::memcmp(b->data, "RIFF", 4) || std::memcmp(b->data + 8, "WAVE", 4)) return false;
  auto u16 = [&](size_t at) { return (uint32_t)b->data[at] | (uint32_t)b->data[at + 1] << 8; };
  auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
  bool stereo16 = false;
  for (size_t at = 12; at + 8 <= b->size;) {
    const size_t n = u32(at + 4), from = at + 8;
    if (n > b->size - from) return false;
    if (!std::memcmp(b->data + at, "fmt ", 4) && n >= 16) {
      stereo16 = u16(from) == 1 && u16(from + 2) == 2 && u16(from + 14) == 16;
      rate = u32(from + 4);
    } else if (!std::memcmp(b->data + at, "data", 4) && stereo16) {
      const size_t frames = n / 4;
      L.resize(frames);
      R.resize(frames);
      for (size_t i = 0; i < frames; ++i) {
        L[i] = (int16_t)u16(from + i * 4) / 32768.f;
        R[i] = (int16_t)u16(from + i * 4 + 2) / 32768.f;
      }
      return frames > 0 && rate > 0;
    }
    at = from + n + (n & 1);
  }
  return false;
}

}  // namespace fn::frame
