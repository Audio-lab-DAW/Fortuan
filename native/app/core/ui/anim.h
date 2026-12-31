// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 4): animation helpers. No timers: a view that animates calls animate() and reads its
// tweens in tick(now) / paint() with the window's frame time, so every animation runs on the one frame clock.
#pragma once
#include <algorithm>
#include <cmath>

namespace fn::ui {

inline float easeOut(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }
inline float easeInOut(float t) { return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2; }

// Energy saver, Less motion: what moves only to be pretty stands still. Fades and slides that say something go on (Tween::instant
// is the switch that ends those too). A new move that comes by itself asks standing().
inline bool stillNow = false;

struct Tween {
  inline static bool instant = false;  // Settings > Look > Fewer animations: every fade and slide ends at once
  float from = 0, to = 0;
  double t0 = 0, dur = 0;
  void start(float a, float b, double now, double d) { from = a; to = b; t0 = now; dur = instant ? 0 : d; }
  void jump(float v) { from = to = v; dur = 0; }
  float at(double now) const {
    if (dur <= 0 || now >= t0 + dur) return to;
    float k = (float)std::clamp((now - t0) / dur, 0.0, 1.0);
    return from + (to - from) * easeOut(k);
  }
  bool running(double now) const { return dur > 0 && now < t0 + dur; }
};

inline bool standing() { return stillNow || Tween::instant; }

// A tween that starts on the frame clock. aim() only notes where it goes; the first tick after it starts it at that frame's
// time (at rest the window's clock is the time of a frame long ago, so a tween started from now() would be over at once).
struct Glide {
  Tween w;
  float to = 0;
  double dur = 0;
  bool pend = false;
  bool aim(float v, double d) { if (v == to) return false; to = v; dur = d; pend = true; return true; }
  bool step(double now) { if (pend) { w.start(w.at(now), to, now, dur); pend = false; } return w.running(now); }
  float at(double now) const { return w.at(now); }
  void end() { w.jump(to); pend = false; }
};

// a quick spring: it goes a little past where it is sent and comes back. Its first picture after a rest only starts its clock
struct Spring {
  float at = 0, speed = 0, to = 0;
  float stiff = 620, damp = 26;  // there after about 0.13 s, an eighth past it, still after 0.35 s
  double last = -1;
  bool aim(float v) { if (v == to) return false; to = v; return true; }
  bool step(double now) {  // true = it still moves
    if (Tween::instant || (at == to && speed == 0)) { end(); return false; }
    double dt = last < 0 ? 0 : std::min(0.05, now - last);
    last = now;
    for (; dt > 0; dt -= 0.004) {  // small steps: the same move at every frame rate
      const float d = (float)std::min(dt, 0.004);
      speed += ((to - at) * stiff - speed * damp) * d;
      at += speed * d;
    }
    if (std::fabs(to - at) < 0.002f && std::fabs(speed) < 0.05f) { end(); return false; }
    return true;
  }
  void end() { at = to; speed = 0; last = -1; }
};

}  // namespace fn::ui
