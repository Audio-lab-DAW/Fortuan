// The page glides on after a flick of two fingers, as on a Mac. X does not say when they are lifted, so fortuan-input.so, which
// sits between it and libinput, does (os/input_shared.h): how often they were lifted, how fast they were, and when fingers came
// down again. The rest is worked out here and given on as momentum scrolling (ScrollEvent::momentum), which dials and faders
// leave alone. No thread, no timer: the main loop asks next().
// The way it fades is macOS's as WebKit has it (MomentumEventDispatcher, BSD; its numbers, not its code): 60 steps a second, the
// fingers' speed fades by 0.975 every 8 ms, quicker once it is slow, and every step goes through the same acceleration as the
// scrolling itself. The screen gets the place between two steps, so it is even at any rate.
#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

#include "os/input_shared.h"

namespace fn::platform {

class Glide {
 public:
  static constexpr double kFrame = 1 / 60.0;
  static constexpr double kLook = 0.004, kWait = 0.15;  // looks so often whether they are lifted, and for so long
  static constexpr double kLift = 0.04;     // without fortuan-input.so: nothing for so long, and they are off
  static constexpr double kLeast = 90;      // counts a second (400 an inch): slower was put there, not thrown
  static constexpr double kEnd = 0.5;       // counts a step

  struct Fingers { bool known = false; uint32_t lifted = 0, touched = 0; float vx = 0, vy = 0, track = 0.3125f; };  // points' directions, counts a second

  void moved(double dx, double dy, double t) {  // two fingers moved the page
    if (fGliding || !fOn || t - fLast > 0.1) { fVx = fVy = 0; fSince = t; }
    fGliding = false;
    const double dt = std::clamp(t - fLast, 0.004, 0.03), k = dt / (dt + 0.025);
    fVx += (dx / dt - fVx) * k;
    fVy += (dy / dt - fVy) * k;
    fLast = t;
    fOn = true;
  }
  void idle(const Fingers& f) { if (!fOn) fLifted = f.lifted; }  // so that a flick shorter than one round of the main loop counts
  void stop() { fOn = fGliding = false; }
  bool gliding() const { return fGliding; }
  // seconds until step() has something to do; < 0 = nothing goes on
  double next(double t, double frame) const { return !fOn ? -1 : fGliding ? std::max(0.0, fLast + frame - t) : kLook; }
  struct Step { double dx, dy; bool begins, ends; };
  std::optional<Step> step(double t, double frame) { return step(t, frame, Fingers()); }
  std::optional<Step> step(double t, double frame, const Fingers& f) {
    if (!fOn) return std::nullopt;
    if (!fGliding) {
      double vx, vy;
      if (f.known) {
        if (f.lifted == fLifted) { if (t - fLast > kWait) stop(); return std::nullopt; }
        fLifted = f.lifted;
        vx = f.vx; vy = f.vy;
      } else {
        if (t - fLast < kLift) return std::nullopt;
        const double k = fLast - fSince < 0.015 ? 0 : 1 / 0.6;  // about what a quick scroll makes of a count
        vx = fVx * k; vy = fVy * k;
      }
      if (std::hypot(vx, vy) < kLeast) { stop(); return std::nullopt; }
      start(vx, vy, f.track);
      fTouched = f.touched;
      fLast = fBegan = t - frame;
      return go(t, true);
    }
    if (f.known && f.touched != fTouched) {  // fingers are back: it stands still under them
      stop();
      return Step{0, 0, false, true};
    }
    if (next(t, frame) > 0) return std::nullopt;
    return go(t, false);
  }

 private:
  struct Axis {
    double raw = 0, mean[9] = {}, at = 0, to = 0;  // counts a step, the last nine, and the place in points now and one step on
    int n = 0;
    void add() { for (int i = 8; i > 0; --i) mean[i] = mean[i - 1]; mean[0] = std::fabs(raw); n = std::min(n + 1, 9); }
    void on(double track) {
      double s = 0;
      add();
      for (int i = 0; i < n; ++i) s += mean[i];
      at = to;
      to += raw * fnScrollGain(track, s / n, kFrame * 1000);
    }
  };
  void start(double vx, double vy, double track) {
    fX = fY = {};
    fX.raw = vx * kFrame;
    fY.raw = vy * kFrame;
    fTrack = track;
    fSteps = 0;
    fDx = fDy = 0;
    fGliding = true;
    fade();
  }
  void fade() {
    const double v = std::hypot(fX.raw, fY.raw) / kFrame, weak = std::max(0.0, (250 - v) / 250);
    const double k = std::pow(0.975 - (0.975 - 0.91) * weak, kFrame * 1000 / 8);
    fX.raw *= k;
    fY.raw *= k;
    fX.on(fTrack);
    fY.on(fTrack);
    ++fSteps;
  }
  Step go(double t, bool begins) {
    fBegan += std::max(0.0, t - fLast - 0.1);  // the app was busy: it goes on from where it was, no jump
    fLast = t;
    const double at = (t - fBegan) / kFrame;
    bool ends = false;
    while (fSteps < at && !(ends = std::max(std::fabs(fX.raw), std::fabs(fY.raw)) < kEnd)) fade();
    const double u = ends ? 1 : at - (fSteps - 1), x = fX.at + (fX.to - fX.at) * u, y = fY.at + (fY.to - fY.at) * u;
    const Step s{x - fDx, y - fDy, begins, ends};
    fDx = x;
    fDy = y;
    if (ends) stop();
    return s;
  }

  double fVx = 0, fVy = 0, fLast = -1, fSince = 0, fBegan = 0, fTrack = 0, fDx = 0, fDy = 0;
  Axis fX, fY;
  int fSteps = 0;
  uint32_t fLifted = 0, fTouched = 0;
  bool fOn = false, fGliding = false;
};

}  // namespace fn::platform
