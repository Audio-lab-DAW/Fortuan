// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: what the web plays (a video in Firefox), added to what goes to the sound card, after the song. It never gets
// into a recording, a mix or the master's meters. The system's web service writes it into a named pipe as 32-bit floats,
// left and right (tools/own-system: fortuan-system/web); the pipe is read at the pace of this card, so the two clocks can
// not drift apart. docs/native-ui/own-system-web.md
// open(), close() and `gain` belong to the UI thread; mix() to the output's real-time thread: no memory, no locks, one small
// read of the pipe per block, and nothing at all while the web is not open.
#pragma once
#if defined(__linux__)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <string>

namespace al {

class WebIn {
 public:
  static WebIn& get() { static WebIn w; return w; }
  std::atomic<float> gain{0.5f};
  std::atomic<int> pipeRate{48000};   // what the web was started with
  std::atomic<int> cardRate{0};       // what the card runs at; 0 = nothing plays yet
  std::atomic<float> peakL{0}, peakR{0};   // the loudest before the volume, until the Outputs window looks (it puts them back to 0)
  std::atomic<uint64_t> frames{0};    // read since the start (the checks look at it)

  bool open(const std::string& path) {   // makes the pipe. It stays open for the whole run: whoever writes finds a reader
    if (fFd.load() >= 0) return true;
    if (mkfifo(path.c_str(), 0600) && errno != EEXIST) return false;
    const int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISFIFO(st.st_mode)) { if (fd >= 0) ::close(fd); return false; }
    fcntl(fd, F_SETPIPE_SZ, 32768);      // 85 ms at 48 kHz; the web counts it in, so picture and sound stay together
    fFd = fd;
    return true;
  }
  void on(bool yes) { fOn = yes; }       // while the web runs

  void mix(float* const* ch, int n, double rate) {
    cardRate.store((int)rate, std::memory_order_relaxed);
    const int fd = fFd.load(std::memory_order_relaxed);
    if (fd < 0 || !fOn.load(std::memory_order_relaxed)) { fRuns = false; fKept = 0; return; }
    const double step = pipeRate.load(std::memory_order_relaxed) / std::max(1.0, rate);
    int there = 0;
    if (ioctl(fd, FIONREAD, &there) || there < 0) return;
    const int have = there / 8;
    // it begins once 20 ms or three blocks are there (never more than the pipe holds), so one late write is not heard
    if (!fRuns) { if (have < std::min(std::max((int)(0.02 * rate), 3 * n), 3000)) return; fRuns = true; fPos = 1; std::memset(fLast, 0, sizeof fLast); fNow = 0; }
    const float to = gain.load(std::memory_order_relaxed), g0 = fNow, dg = (to - g0) / (float)n;
    const bool same = std::fabs(step - 1) < 1e-6;
    int k = 0;                           // frames in the buffer, and the one that is read
    int at = 0;
    float top[2] = {0, 0};
    const auto put = [&](int i, float l, float r) {
      add(ch, i, l, r, g0 + dg * (float)i);
      top[0] = std::max(top[0], std::fabs(l)); top[1] = std::max(top[1], std::fabs(r));
    };
    for (int i = 0; i < n; i++) {
      if (same) {
        if (at == k && !fill(fd, n - i, k, at)) { fRuns = false; break; }
        put(i, fIn[at * 2], fIn[at * 2 + 1]);
        at++;
        continue;
      }
      while (fPos >= 1) {                // another rate: a curve through four frames
        if (at == k && !fill(fd, (int)((n - i) * step) + 1, k, at)) { fRuns = false; break; }
        for (int c = 0; c < 2; c++) { fLast[c][0] = fLast[c][1]; fLast[c][1] = fLast[c][2]; fLast[c][2] = fLast[c][3]; fLast[c][3] = fIn[at * 2 + c]; }
        at++; fPos -= 1;
      }
      if (!fRuns) break;
      put(i, curve(fLast[0]), curve(fLast[1]));
      fPos += step;
    }
    fNow = to;
    if (top[0] > peakL.load(std::memory_order_relaxed)) peakL.store(top[0], std::memory_order_relaxed);
    if (top[1] > peakR.load(std::memory_order_relaxed)) peakR.store(top[1], std::memory_order_relaxed);
    // read ahead by at most one frame of rounding: what is left in the buffer goes into the next block's start
    fKept = k - at;
    if (fKept > 0) std::memmove(fIn, fIn + at * 2, (size_t)fKept * 8);
  }

 private:
  bool fill(int fd, int want, int& k, int& at) {
    if (fKept > 0) { k = fKept; at = 0; fKept = 0; return true; }
    const ssize_t got = ::read(fd, fIn, (size_t)std::clamp(want, 1, kMost) * 8);
    k = got > 0 ? (int)(got / 8) : 0; at = 0;
    frames.fetch_add((uint64_t)k, std::memory_order_relaxed);
    return k > 0;
  }
  static void add(float* const* ch, int i, float l, float r, float g) { ch[0][i] += l * g; ch[1][i] += r * g; }
  float curve(const float* p) const {
    const float t = (float)fPos, a = p[3] - p[2] - p[0] + p[1], b = p[0] - p[1] - a;
    return ((a * t + b) * t + p[2] - p[0]) * t + p[1];
  }
  static constexpr int kMost = 4096;
  std::atomic<int> fFd{-1};
  std::atomic<bool> fOn{false};
  bool fRuns = false;
  double fPos = 1;
  float fLast[2][4] = {}, fNow = 0;
  int fKept = 0;
  float fIn[kMost * 2] = {};
};

}  // namespace al
#endif
