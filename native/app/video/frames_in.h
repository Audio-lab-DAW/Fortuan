// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the three decoders of frames.h share. Not for the rest of the app.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "video/frames.h"

namespace fn::video {

constexpr double kSlack = 0.001;   // times in files are rounded, some to whole milliseconds
constexpr double kReadOn = 1.5;    // seconds ahead that are read through rather than sought

inline bool halted(const std::atomic<bool>* s) { return s && s->load(std::memory_order_relaxed); }

double exactRate(double fps);                                    // 23.9761 is 24000/1001
void fitInto(int w, int h, int maxW, int maxH, int& ow, int& oh);  // same shape, never larger
std::string codecName(const std::string& fourcc);                // "" = not known
double timecodeSeconds(int64_t frames, int perSecond, bool drop);  // a frame count to what its label reads

// what the computer's own decoders do not tell about mov and mp4, out of the file itself
struct MovFacts {
  struct Edit { double skip = 0, wait = 0; };  // what a track leaves out of its start, and how long it waits to begin, in seconds
  double tc = -1, dur = -1;
  Edit picture;
  std::vector<Edit> sounds;  // by track
};
MovFacts movFacts(const std::string& path);

// BGRA rows (stride may be negative) to an upright RGBA frame of ow x oh; turns = quarters clockwise
void takeBgra(const uint8_t* top, ptrdiff_t stride, int w, int h, int turns, int ow, int oh, Frame& out);

// 32-bit float sound that comes in pieces with times, laid down so that sample 0 is time 0
struct Laid {
  std::vector<float> L, R;
  double rate = 0;
  void expect(double seconds);
  void add(const float* p, size_t frames, int ch, double at);
 private:
  size_t fAt = 0;
  bool fAny = false;
};

// The frame at a time, out of frames that come in a row. S has at and len
template <class S>
class Walk {
 public:
  void clear() { fCur.reset(); fNext.reset(); fEnd = false; }
  bool reaches(double sec) const { return fCur && sec + kSlack >= fCur->at && sec <= fCur->at + kReadOn; }
  // read(S&) gives the next one, false = no more. null = none there, or stopped. The answer may lie after sec if the row began there
  template <class R>
  const S* to(double sec, R read, const std::atomic<bool>* stop) {
    while (!halted(stop)) {
      if (fNext && (!fCur || fNext->at <= sec + kSlack)) { fCur = std::move(fNext); fNext.reset(); }
      if (fNext) return &*fCur;
      if (fEnd) return fCur && sec < fCur->at + std::max(fCur->len, kSlack) ? &*fCur : nullptr;
      S s;
      if (!read(s)) { fEnd = true; continue; }
      if (fCur && s.at > fCur->at) fCur->len = s.at - fCur->at;  // truer than what the file says when rates change
      fNext = std::move(s);
    }
    return nullptr;
  }
 private:
  std::optional<S> fCur, fNext;
  bool fEnd = false;
};

}  // namespace fn::video
