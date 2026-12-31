// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The open video for the app's views: the frame to show now, the small pictures of the film strip, and where the picture cuts.
// Everything is asked for and read on the UI thread; two threads decode. `wake` is called from them when something came: the
// app then calls pump(), which calls onFrame / onStrip / onCuts, so nothing polls and a standing picture costs nothing.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"
#include "video/frames.h"

namespace fn::video {

struct Cut {
  double at = 0;        // the first frame of the new shot
  float strength = 1;   // 0..1, how sure
};

class Film {
 public:
  Film(std::string path, std::function<void()> wake);
  ~Film();
  bool ready() const;                 // it was read; info() is true from now on
  const std::string& error() const;   // "" = none
  const Info& info() const;
  const std::string& path() const;

  // The picture. want(): what is on screen now. While playing, frames ahead are decoded, and one that comes too late is left
  // out rather than waited for. A size is rounded up a little, so a window that is dragged does not start over at each pixel.
  // now(): the newest one that is not after that time, else the nearest there is until the right one comes (no black flashes
  // on the way back); null = none yet
  void want(double sec, bool playing, int maxW, int maxH);
  sk_sp<SkImage> now(double sec);
  double shownAt() const;             // the time of what now() gave last, -1 = none
  bool shown(double sec) const;       // now(sec) would give the same picture as last time

  // The strip: a small picture of the frame at `sec`. null = it is on its way (onStrip when some came). Kept in memory, sizes
  // within a budget; asked again after the view moved, pictures no longer asked for are not made
  sk_sp<SkImage> thumb(double sec, int h);

  // The cuts, found once in the background, low priority. Empty until onCuts
  void findCuts();
  double cutsProgress() const;        // 0..1, 1 = done, -1 = not asked for. onCuts also comes as it moves on, every 2%
  std::vector<Cut> cuts() const;

  // the sound of the file, read in the background; done is called from pump()
  struct Sound { std::vector<float> L, R; double rate = 48000; std::string err; };
  void readSound(std::function<void(Sound&&)> done);

  // how loud its sound is, for a small wave: the peaks of kWave stretches a second, 0..255. null = not read yet (asked for with
  // the first call, onStrip when it came), empty = it has none, or is too long to be read for that
  static constexpr int kWave = 100;
  std::shared_ptr<const std::vector<uint8_t>> wave();

  // no view shows it: pictures and strip stop, their decoders and the frames ahead go. Cuts and sound that were asked for go on
  void rest(bool on);
  void pump();
  std::function<void()> onReady;      // read, or not: see error()
  std::function<void()> onFrame, onStrip, onCuts;  // any of them may delete the Film

 private:
  struct Impl;
  std::shared_ptr<Impl> fI;
};

// The cut finder by itself: feed it every frame in order, small (about 64 x 36). Hard cuts and flashes told apart; slow
// fades give no cut
class CutFinder {
 public:
  void add(const Frame& f);
  std::vector<Cut> done();
 private:
  struct Look {  // a frame in few numbers: its colours by place, and how much of each there is
    double at = 0;
    float place[16 * 9 * 3];
    float share[3][32];
  };
  static float between(const Look& a, const Look& b);
  std::vector<Look> fLast;              // the newest at the back, about a third of a second
  std::vector<float> fDiff;             // to the frame before
  std::vector<double> fAt;
  std::vector<bool> fFlash;
};

}  // namespace fn::video
