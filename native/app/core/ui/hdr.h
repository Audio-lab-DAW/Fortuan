// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: light above white on HDR screens (Ilja, 31 Dec 2026; docs/native-ui/hdr.md).
//
// The whole interface stays as it is: what was white stays exactly that white. Only what asks through shine() is drawn
// brighter, and only small things that move or flash (the playhead, a meter's hot peak), so an OLED cannot burn them in.
// The platform reports what the screen under the window can do (Host::screenLight), AppCore decides (hdrPlan) and writes
// `hdr`; the platform then draws into a 16-bit float picture while hdr.on, and into the usual 8-bit one otherwise.
// No screen is known by name: any screen the system calls HDR works, today's and later ones.
#pragma once
#include <string>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPaint.h"

namespace fn::ui {

struct ScreenLight {       // what the platform knows of the screen under the window
  float headroom = 1;      // how many times brighter than white the screen can go now that HDR is asked of it (1 = not HDR)
  float white = 1;         // Windows: where the system puts white, in the units of its float picture (80 nits = 1); else 1
};

struct HdrOut {            // what the window draws with; set by AppCore alone (tests set it)
  bool on = false;         // the picture is 16-bit float and may hold values above white
  float peak = 1;          // the brightest shine() draws, times white (linear light)
  float white = 1;         // ScreenLight::white, for the platform
  bool operator==(const HdrOut&) const = default;
};
inline HdrOut hdr;

enum class HdrPick { Off, Soft, Normal, Strong };  // Settings > Performance > "HDR light"
HdrPick hdrPickOf(const std::string& v);           // "off" "soft" "on" "strong"

// saving = the Energy saver's lighter look or Lightest look; slow = the guard found frames too slow with HDR
HdrOut hdrPlan(const ScreenLight& s, HdrPick pick, bool saving, bool slow);

// Frame rate comes first: if the graphics chip needs most of a frame's time while HDR is on, HDR goes off until the next
// start. Fed one drawn frame at a time; true from then on.
class HdrGuard {
 public:
  bool feed(double gpuMs, double periodMs);
  bool slow() const { return fSlow; }
  static constexpr int kFrames = 240;      // judged together
  static constexpr double kShare = 0.75;   // of the time between two frames
 private:
  double fGpu = 0, fPeriod = 0;
  int fN = 0;
  bool fSlow = false;
};

// what a lit thing is: how much of the screen's room above white it takes
enum class Shine { Playhead, Peak, Clip, Beat };

// c as light: unchanged while HDR is off or amount is 0. Channels above 1 are extended sRGB (encoded like the rest, so
// blending and text stay as they are).
SkColor4f shine(SkColor c, Shine s, float amount = 1);
// a plain fill of that light
SkPaint shinePaint(SkColor c, Shine s, float amount = 1);

// a picture kept beside the window's own must hold the same light: 16-bit float when the canvas is, else as before
SkImageInfo pictureInfo(const SkCanvas* c, SkISize size, sk_sp<SkColorSpace> cs);

// Windows' float picture is linear with 80 nits = 1: this colour space puts our white where the system's white is
sk_sp<SkColorSpace> linearScaled(float white);

}  // namespace fn::ui
