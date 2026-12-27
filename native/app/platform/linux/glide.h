// The page glides on after a flick of two fingers, as on a Mac: Linux only says how the fingers move, and X does not say when
// they are lifted. So: 40 ms after the last movement of a quick scroll the rest is worked out here and given on as momentum
// scrolling (ScrollEvent::momentum), which dials and faders leave alone. No thread, no timer: the main loop asks next().
#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace fn::platform {

class Glide {
 public:
  static constexpr double kLift = 0.04;     // nothing for so long: the fingers are off
  static constexpr double kSlow = 0.325;    // seconds until 37 % of the speed is left
  static constexpr double kLeast = 260, kMost = 9000, kEnd = 18;  // points a second

  void moved(double dx, double dy, double t) {  // two fingers moved the page
    if (fGliding || t - fLast > kLift) { fVx = fVy = 0; fSince = t; }
    fGliding = false;
    const double dt = std::clamp(t - fLast, 0.004, 0.03), k = dt / (dt + 0.025);
    fVx += (dx / dt - fVx) * k;
    fVy += (dy / dt - fVy) * k;
    fLast = t;
    fOn = true;
  }
  void stop() { fOn = fGliding = false; }
  bool gliding() const { return fGliding; }
  // seconds until step() has something to do; < 0 = nothing goes on
  double next(double t, double frame) const { return !fOn ? -1 : std::max(0.0, (fGliding ? fLast + frame : fLast + kLift) - t); }
  struct Step { double dx, dy; bool begins, ends; };
  std::optional<Step> step(double t, double frame) {
    if (!fOn || next(t, frame) > 0) return std::nullopt;
    const bool begins = !fGliding;
    if (begins) {
      const double v = std::hypot(fVx, fVy);
      if (v < kLeast || fLast - fSince < 0.015) { stop(); return std::nullopt; }  // it was put there, not thrown
      if (v > kMost) { fVx *= kMost / v; fVy *= kMost / v; }
      fGliding = true;
      fLast = t - frame;
    }
    const double dt = std::min(t - fLast, 0.05), left = std::exp(-dt / kSlow), way = kSlow * (1 - left);
    Step s{fVx * way, fVy * way, begins, false};
    fVx *= left;
    fVy *= left;
    fLast = t;
    if (std::hypot(fVx, fVy) < kEnd) { stop(); s.ends = true; }
    return s;
  }

 private:
  double fVx = 0, fVy = 0, fLast = -1, fSince = 0;
  bool fOn = false, fGliding = false;
};

}  // namespace fn::platform
