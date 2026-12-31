// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: what Settings > System says about the trackpad, mice and keyboards, shared with programs/fortuan-input.c, which
// sits between X and libinput. One small file in memory, /run/fortuan/input: the app writes it, X reads it at the next touch,
// so a slider is felt while it moves. `prepare` puts the kept copy (data/input) there at every start. C and C++.
#pragma once
#include <stdint.h>

#define FN_INPUT_FILE "/run/fortuan/input"
#define FN_INPUT_MAGIC 0x32494E46u /* "FNI2": another layout, another number */

enum { FN_PAD = 0, FN_MOUSE = 1 };
enum { FN_ACCEL_OFF, FN_ACCEL_MAC, FN_ACCEL_LINUX, FN_ACCEL_SOFT, FN_ACCEL_TWO, FN_ACCEL_FINE, FN_ACCEL_OWN, FN_ACCEL_KINDS };
#define FN_OWN_POINTS 4
#define FN_OWN_STEP 0.75 /* the own curve's points stand at 0, 75, 150 and 225 mm a second */

typedef struct {
  float speed;       /* 1 = as it is; with FN_ACCEL_MAC only less than 1, for a mouse slower than macOS can */
  uint32_t accel;    /* FN_ACCEL_ */
  uint32_t natural;  /* the page follows the fingers */
  float scroll;      /* 1 = as it is */
  float track;       /* the Mac's own "Tracking speed", 0 to 3 (FN_ACCEL_MAC) */
} FnPointer;

typedef struct {
  uint32_t magic;
  uint32_t turn;     /* one more after every change */
  FnPointer to[2];
  float own[FN_OWN_POINTS];
  uint32_t tap;      /* a tap clicks */
  uint32_t grab;     /* three fingers grab */
  uint32_t resting;  /* the trackpad rests while something is typed: only while a text field has the keys */
  uint32_t fix;      /* the same key again too soon is dropped */
  uint32_t fixMs;
  uint8_t keyMs[256];     /* a key's own time, 0 = fixMs; by the kernel's key numbers */
  uint32_t doubled[256];  /* how often a key came again too soon, counted with the fix off too; written by X */
  float scale;            /* pixels for one of macOS's points */
  float scrollTrack;      /* the Mac's own "Scrolling speed", 0 to 3 */
  /* written by X, for the glide (platform/linux/glide.h) */
  float flick[2];         /* how fast two fingers moved as they were lifted, across and down: counts a second */
  uint32_t lifted;        /* one more each time they are lifted after scrolling */
  uint32_t touched;       /* one more each time fingers come down on the trackpad */
} FnInput;

static inline void fnInputUsual(FnInput* s) {
  FnInput z = {0};
  int k;
  *s = z;
  s->magic = FN_INPUT_MAGIC;
  for (k = 0; k < 2; ++k) { s->to[k].speed = 1; s->to[k].accel = FN_ACCEL_MAC; s->to[k].scroll = 1; s->to[k].track = k == FN_MOUSE ? 0 : 0.6875f; }
  s->to[FN_PAD].natural = 1;
  s->own[0] = 0.5f; s->own[1] = 0.7f; s->own[2] = 1.3f; s->own[3] = 2.1f;
  s->tap = 1;
  s->fixMs = 40;
  s->scale = 1.75f;
  s->scrollTrack = 0.3125f;
}

#ifdef __cplusplus
#include <cmath>
#define FN_M(f) std::f
#else
#include <math.h>
#define FN_M(f) f
#endif
/* ---- macOS's own acceleration. The rule is the one Apple publishes in IOHIDFamily (written anew here), the numbers are what macOS
   13.7.8 says about Ilja's MacBook Pro of 2017 and the mouse on it (hidutil, 30 Dec 2026). A report's way in counts (400 an inch)
   gives a way in points: f(x) = l x + (p x)^2 + (c x)^3, from tangent t on a straight line, from r on a root. */
typedef struct { float at, l, p, c, t, r; } FnCurve;
#define FN_CURVES 10
#define FN_COUNTS_PER_MM (400 / 25.4)
enum { FN_CURVE_PAD, FN_CURVE_MOUSE, FN_CURVE_SCROLL };
static inline const FnCurve* fnCurves(int which) {
  static const FnCurve pad[FN_CURVES] = {{0, 1, 0, 0, 7.4f, 21}, {0.125f, 0.99f, 0.5f, 0.08f, 7.3f, 20}, {0.5f, 0.98f, 0.66f, 0.1f, 7.2f, 19}, {0.6875f, 0.96f, 0.83f, 0.12f, 7.1f, 18},
      {0.875f, 0.94f, 1, 0.15f, 7, 17}, {1, 0.92f, 1.15f, 0.18f, 7, 16}, {1.5f, 0.89f, 1.3f, 0.21f, 7, 15}, {2, 0.86f, 1.45f, 0.24f, 7, 14}, {2.5f, 0.83f, 1.66f, 0.28f, 7, 13}, {3, 1, 1.88f, 0.36f, 7, 12}};
  static const FnCurve mouse[FN_CURVES] = {{0, 1, 0, 0, 8, 0}, {0.125f, 0.92f, 0.4f, 0.08f, 8.2f, 19}, {0.5f, 0.93f, 0.55f, 0.1f, 8.3f, 18}, {0.6875f, 0.94f, 0.71f, 0.12f, 8.4f, 17},
      {0.875f, 0.95f, 0.88f, 0.15f, 8.5f, 16}, {1, 0.96f, 1.06f, 0.18f, 8.6f, 15}, {1.5f, 0.97f, 1.25f, 0.22f, 8.7f, 14}, {2, 0.98f, 1.45f, 0.27f, 8.8f, 13}, {2.5f, 0.99f, 1.66f, 0.33f, 8.9f, 12}, {3, 1, 1.88f, 0.4f, 9, 12}};
  static const FnCurve scroll[FN_CURVES] = {{0, 1, 0, 0, 6, 12}, {0.125f, 0.95f, 0.6f, 0, 6.2f, 12}, {0.5f, 0.9f, 0.9f, 0, 6.4f, 12}, {0.6875f, 0.85f, 1.2f, 0, 6.6f, 12},
      {0.875f, 0.8f, 1.4f, 0, 6.8f, 12}, {1, 0.75f, 1.6f, 0, 7, 12}, {1.5f, 0.7f, 1.8f, 0, 7.2f, 12}, {2, 0.65f, 2, 0, 7.4f, 12}, {2.5f, 0.6f, 2.2f, 0, 7.6f, 12}, {3, 0.55f, 2.4f, 0, 7.8f, 12}};
  return which == FN_CURVE_PAD ? pad : which == FN_CURVE_MOUSE ? mouse : scroll;
}
/* points for each count when a report brings `counts` */
static inline double fnMacGain(int which, double track, double counts) {
  const FnCurve *k = fnCurves(which), *a = k, *b = k;
  double u = 0, x = counts * 67 / 400, l, p, c, t, r, y, m, n;
  int i;
  if (!(track >= 0)) track = 0;
  if (track > 3) track = 3;
  if (!(x > 1e-6)) x = 1e-6;
  if (x > 1e4) x = 1e4;
  for (i = 0; i + 1 < FN_CURVES; ++i) if (track >= k[i].at) { a = k + i; b = k + i + 1; u = (track - a->at) / (b->at - a->at); }
#define FN_MIX(f) (a->f + (b->f - a->f) * u)
  l = FN_MIX(l); p = FN_MIX(p); c = FN_MIX(c); t = FN_MIX(t); r = FN_MIX(r);
#undef FN_MIX
  if (!a->r) r = u > 0 ? b->r : 0;   /* the slowest mouse has no root at all: no way between "never" and a speed */
  p *= p; c *= c * c;
  if (x <= t) y = l * x + p * x * x + c * x * x * x;
  else {
    m = l + 2 * p * t + 3 * c * t * t;                       /* the line that touches the curve at t */
    n = l * t + p * t * t + c * t * t * t - m * t;
    y = m * (r > 0 && x > r ? r : x) + n;
    if (r > 0 && x > r) y = FN_M(sqrt)(y * y + 2 * y * m * (x - r));   /* the root that touches the line at r */
  }
  return y * 96 / 67 / counts;
}
/* Scrolling: the same rule for each direction by itself, but the speed is evened out over the last reports: `mean` counts, `ms` apart */
static inline double fnScrollGain(double track, double mean, double ms) {
  const double v = (2 / 65536.0 * ms * ms - 955 / 65536.0 * ms + 98369 / 65536.0) * mean;
  const double w = v > 1e-4 ? v : 1e-4;
  return fnMacGain(FN_CURVE_SCROLL, track, w);
}
/* How much further the pointer goes when the finger moves at v (1 = 100 mm a second). Settings draws the same. */
static inline double fnAccel(uint32_t kind, const float* own, double v) {
  double g;
  switch (kind) {
    case FN_ACCEL_MAC:   /* only for the picture, at the usual tracking speed: in the others' unit, on a sharp screen */
      return fnMacGain(FN_CURVE_PAD, 0.6875, (v > 0.01 ? v : 0.01) * 100 * FN_COUNTS_PER_MM / 120) * 1.75 * 400 / (1000 * 0.9 * 0.2968);
    case FN_ACCEL_LINUX:   /* only for the picture: X takes libinput's own, which is this one */
      if (v < 0.07) return 0.33 + v * 9.5;
      if (v < 1.3) return 1;
      g = 1 + 0.278 * (v / 1.3) * (v - 1.3);
      return g < 5.3 ? g : 5.3;
    case FN_ACCEL_SOFT: return 0.8 + 1.1 * (1 - FN_M(exp)(-v * 1.3));
    case FN_ACCEL_TWO: return 0.5 + 1.7 / (1 + FN_M(exp)(-(v - 0.8) * 9));
    case FN_ACCEL_FINE: g = v * v * 0.35; return 0.35 + (g < 1.1 ? g : 1.1);
    case FN_ACCEL_OWN: {
      double at = v / FN_OWN_STEP;
      int i = (int)at;
      if (at < 0) return own[0];
      if (i >= FN_OWN_POINTS - 1) return own[FN_OWN_POINTS - 1];
      return own[i] + (own[i + 1] - own[i]) * (at - i);
    }
    default: return 1;
  }
}
#undef FN_M
