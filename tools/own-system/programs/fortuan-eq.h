// The sound of an output of Fortuan OS: equalizer, limiter, and for the MacBook's speakers the split into tweeters and woofers.
// Nothing here waits, allocates or reads files: it runs inside Fortuan's sound thread. Settings: see eq_parse.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#define EQ_MOST 32
#define EQ_PI 3.14159265358979323846

typedef struct { double b0, b1, b2, a1, a2; } eq_c;
typedef struct { double x, y; } eq_s;
typedef struct { char kind; double f, g, q; } eq_band;   // kind: b bell, l low shelf, h high shelf, c low cut, d high cut (12 dB an octave each)
typedef struct { int n; eq_band band[EQ_MOST]; double split; } eq_set;   // split: Hz between woofers and tweeters

static inline eq_c eq_coef(const eq_band *p, double rate) {
  const double f = fmin(fmax(p->f, 10), rate * 0.45), q = fmin(fmax(p->q, 0.1), 40), g = fmin(fmax(p->g, -40), 18);
  const double w = 2 * EQ_PI * f / rate, c = cos(w), al = sin(w) / (2 * q), A = pow(10, g / 40), r = 2 * sqrt(A) * al;
  double b0, b1, b2, a0, a1, a2;
  switch (p->kind) {
  case 'l': b0 = A*(A+1-(A-1)*c+r); b1 = 2*A*(A-1-(A+1)*c); b2 = A*(A+1-(A-1)*c-r); a0 = A+1+(A-1)*c+r; a1 = -2*(A-1+(A+1)*c); a2 = A+1+(A-1)*c-r; break;
  case 'h': b0 = A*(A+1+(A-1)*c+r); b1 = -2*A*(A-1+(A+1)*c); b2 = A*(A+1+(A-1)*c-r); a0 = A+1-(A-1)*c+r; a1 = 2*(A-1-(A+1)*c); a2 = A+1-(A-1)*c-r; break;
  case 'c': b0 = (1+c)/2; b1 = -(1+c); b2 = b0; a0 = 1+al; a1 = -2*c; a2 = 1-al; break;
  case 'd': b0 = (1-c)/2; b1 = 1-c; b2 = b0; a0 = 1+al; a1 = -2*c; a2 = 1-al; break;
  default: b0 = 1+al*A; b1 = -2*c; b2 = 1-al*A; a0 = 1+al/A; a1 = b1; a2 = 1-al/A;
  }
  return (eq_c){b0/a0, b1/a0, b2/a0, a1/a0, a2/a0};
}
static inline double eq_run(const eq_c *c, eq_s *s, double x) {
  const double y = c->b0 * x + s->x;
  s->x = c->b1 * x - c->a1 * y + s->y; s->y = c->b2 * x - c->a2 * y;
  return y;
}

// One line a setting: "band <kind> <Hz> <dB> <Q>", "split <Hz>". 0: not a whole file (it has to end with "end"), keep what was there
static inline int eq_parse(const char *text, eq_set *out) {
  eq_set s = {0}; int whole = 0;
  while (*text) {
    char k; double f, g, q;
    if (sscanf(text, "band %c %lf %lf %lf", &k, &f, &g, &q) == 4) {
      if (!strchr("blhcd", k) || !isfinite(f) || !isfinite(g) || !isfinite(q) || s.n == EQ_MOST) return 0;
      s.band[s.n++] = (eq_band){k, f, g, q};
    } else if (sscanf(text, "split %lf", &f) == 1) { if (!isfinite(f)) return 0; s.split = fmin(fmax(f, 800), 8000); }
    else if (!strncmp(text, "end", 3)) { whole = 1; break; }
    else if (*text != '#' && *text != '\n') return 0;
    if (!(text = strchr(text, '\n'))) break;
    text++;
  }
  if (whole) *out = s;
  return whole;
}

// What counts for every output at once: "dim <dB>" (0 = off), "mono", the last line "end". No file is the same as nothing of it.
typedef struct { double dim; int mono; } eq_mon;
static inline int eq_parse_mon(const char *text, eq_mon *out) {
  eq_mon m = {0}; double g;
  while (*text) {
    if (sscanf(text, "dim %lf", &g) == 1) { if (!isfinite(g)) return 0; m.dim = fmin(fmax(g, -60), 0); }
    else if (!strncmp(text, "mono", 4)) m.mono = 1;
    else if (!strncmp(text, "end", 3)) { *out = m; return 1; }
    if (!(text = strchr(text, '\n'))) break;
    text++;
  }
  return 0;
}

typedef struct { eq_c c[EQ_MOST], lo, hi; int n, split; eq_s s[2][EQ_MOST], lows[2][2], highs[2][2]; } eq_chain;
typedef struct { eq_chain now, was; double rate, gain[2], dim, dim_to, mono, mono_to; int fade, fades; } eq_state;   // gain: the limiters, woofers (or everything) and tweeters. dim: dB now and where it goes; mono: 0..1 now and where it goes

static inline void eq_init(eq_state *e, double rate) { memset(e, 0, sizeof *e); e->rate = rate; e->gain[0] = e->gain[1] = 1; e->fades = (int)(rate * 0.02); }
// New settings: the old and the new run side by side for 20 ms, so that nothing clicks. fresh: nothing played yet
static inline void eq_use(eq_state *e, const eq_set *s, int split, int fresh) {
  e->was = e->now; e->fade = fresh ? 0 : e->fades;
  e->now.n = s->n;
  for (int i = 0; i < s->n; i++) e->now.c[i] = eq_coef(&s->band[i], e->rate);
  if (s->n != e->was.n) memset(e->now.s, 0, sizeof e->now.s);
  e->now.split = split && s->split > 0;
  if (!e->now.split) return;
  const eq_band lo = {'d', s->split, 0, sqrt(0.5)}, hi = {'c', s->split, 0, sqrt(0.5)};   // each twice: Linkwitz-Riley, 24 dB an octave, flat together
  e->now.lo = eq_coef(&lo, e->rate); e->now.hi = eq_coef(&hi, e->rate);
}
static inline void eq_step(eq_chain *c, const double in[2], double out[4]) {
  for (int k = 0; k < 2; k++) {
    double v = in[k];
    for (int i = 0; i < c->n; i++) v = eq_run(&c->c[i], &c->s[k][i], v);
    out[k] = out[k + 2] = v;
    if (c->split) {
      out[k] = eq_run(&c->hi, &c->highs[k][1], eq_run(&c->hi, &c->highs[k][0], v));
      out[k + 2] = eq_run(&c->lo, &c->lows[k][1], eq_run(&c->lo, &c->lows[k][0], v));
    }
  }
}
// The limiter: turns down in the very sample that would go over full scale, comes back within about 0.1 s, left and right together
static inline double eq_limit(double *gain, double back, double a, double b) {
  const double most = fmax(fabs(a), fabs(b));
  *gain += (1 - *gain) * back;
  if (most * *gain > 0.98) *gain = 0.98 / most;
  return *gain;
}
// Dim comes within 10 ms and goes over a second and a half: what was too loud must not jump back
static inline void eq_use_mon(eq_state *e, const eq_mon *m, int fresh) { e->dim_to = m->dim; e->mono_to = m->mono; if (fresh) { e->dim = e->dim_to; e->mono = e->mono_to; } }
static inline double eq_go(double now, double to, double down, double up) { return now > to ? fmax(to, now - down) : fmin(to, now + up); }
static inline int eq_idle(const eq_state *e) { return e->dim == 0 && e->dim_to == 0 && e->mono == 0 && e->mono_to == 0 && !e->now.n && !e->now.split && !e->fade && e->gain[0] > 0.9999 && e->gain[1] > 0.9999; }
// one frame in, four out: tweeters left and right, woofers left and right (all the same as left and right without a split)
static inline void eq_frame(eq_state *e, const double at[2], double out[4]) {
  const double mid = (at[0] + at[1]) / 2;
  e->mono = eq_go(e->mono, e->mono_to, 50 / e->rate, 50 / e->rate);
  const double in[2] = {at[0] + (mid - at[0]) * e->mono, at[1] + (mid - at[1]) * e->mono};
  eq_step(&e->now, in, out);
  if (e->fade) {
    double o[4]; const double t = (double)e->fade-- / e->fades;
    eq_step(&e->was, in, o);
    for (int i = 0; i < 4; i++) out[i] += (o[i] - out[i]) * t;
  }
  const double back = 1 / (e->rate * 0.05), hi = eq_limit(&e->gain[1], back, out[0], out[1]), lo = eq_limit(&e->gain[0], back, out[2], out[3]);
  // the two halves of the speakers turn down together: a loud bass must not make the sound sharp
  double g = fmin(lo, hi);
  if (e->dim != e->dim_to) e->dim = eq_go(e->dim, e->dim_to, 2000 / e->rate, 20 / 1.5 / e->rate);
  if (e->dim != 0) g *= exp(e->dim * 0.11512925464970229);
  for (int i = 0; i < 4; i++) out[i] *= g;
}
static inline void eq_rest(eq_state *e) {   // after every block: no numbers near zero that make the processor slow
  double *p = (double *)&e->now.s, *q = (double *)(&e->now.highs + 1);
  for (; p < q; p++) if (!(fabs(*p) > 1e-18)) *p = 0;   // also turns a broken number back into silence
}
