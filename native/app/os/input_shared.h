// Fortuan OS: what Settings > System says about the trackpad, mice and keyboards, shared with programs/fortuan-input.c, which
// sits between X and libinput. One small file in memory, /run/fortuan/input: the app writes it, X reads it at the next touch,
// so a slider is felt while it moves. `prepare` puts the kept copy (data/input) there at every start. C and C++.
#pragma once
#include <stdint.h>

#define FN_INPUT_FILE "/run/fortuan/input"
#define FN_INPUT_MAGIC 0x31494E46u /* "FNI1": another layout, another number */

enum { FN_PAD = 0, FN_MOUSE = 1 };
enum { FN_ACCEL_OFF, FN_ACCEL_MAC, FN_ACCEL_LINUX, FN_ACCEL_SOFT, FN_ACCEL_TWO, FN_ACCEL_FINE, FN_ACCEL_OWN, FN_ACCEL_KINDS };
#define FN_OWN_POINTS 4
#define FN_OWN_STEP 0.75 /* the own curve's points stand at 0, 75, 150 and 225 mm a second */

typedef struct {
  float speed;       /* 1 = as it is; trackpad 0.25 to 4, mouse 0.05 to 1.25 */
  uint32_t accel;    /* FN_ACCEL_ */
  uint32_t natural;  /* the page follows the fingers */
  float scroll;      /* 1 = as it is */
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
} FnInput;

static inline void fnInputUsual(FnInput* s) {
  FnInput z = {0};
  int k;
  *s = z;
  s->magic = FN_INPUT_MAGIC;
  for (k = 0; k < 2; ++k) { s->to[k].speed = k == FN_MOUSE ? 0.25f : 1; s->to[k].accel = FN_ACCEL_MAC; s->to[k].scroll = 1; }
  s->to[FN_PAD].natural = 1;
  s->own[0] = 0.5f; s->own[1] = 0.7f; s->own[2] = 1.3f; s->own[3] = 2.1f;
  s->tap = 1;
  s->fixMs = 40;
}

#ifdef __cplusplus
#include <cmath>
#define FN_M(f) std::f
#else
#include <math.h>
#define FN_M(f) f
#endif
/* How much further the pointer goes when the finger moves at v (1 = 100 mm a second). Settings draws the same. */
static inline double fnAccel(uint32_t kind, const float* own, double v) {
  double g;
  switch (kind) {
    case FN_ACCEL_MAC: g = v * 1.1; return 0.55 + (g < 1.9 ? g : 1.9);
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
