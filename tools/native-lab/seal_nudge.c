// "Another computer" on this one: a library that turns the last digit of about one answer in eight of sin, exp, pow and the
// rest, as Apple's, Microsoft's and Linux's own maths differ from each other. What the seal says about a song rendered with
// it is what another system would say; a device that grows such a digit until it can be heard should use dsp/al_same.h.
//   cc -O1 -fno-builtin -shared -fPIC seal_nudge.c -o nudge.so -ldl -lm
//   alseal take song.json a.seal;  LD_PRELOAD=./nudge.so alseal take song.json b.seal;  seal_compare a.seal b.seal     (Linux)
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <string.h>
double nextafter(double, double);
float nextafterf(float, float);
static int pick(double a, double b) {
    uint64_t u, v; memcpy(&u, &a, 8); memcpy(&v, &b, 8);
    u = (u ^ (v * 31)) * 0x9E3779B97F4A7C15ull; u ^= u >> 31; u *= 0xBF58476D1CE4E5B9ull; u >>= 60;
    return u == 0 ? 1 : u == 1 ? -1 : 0;
}
static double nudge(double r, int k) { return !k || r == 0 || r == 1 || r == -1 || r - r != 0 ? r : nextafter(r, k > 0 ? 1e308 : -1e308); }
static float nudgef(float r, int k) { return !k || r == 0 || r == 1 || r == -1 || r - r != 0 ? r : nextafterf(r, k > 0 ? 1e38f : -1e38f); }
#define ONE_(T, name, by) T name(T x) { static T (*real)(T); if (!real) real = (T(*)(T))dlsym(RTLD_NEXT, #name); return by(real(x), pick(x, 0)); }
#define TWO_(T, name, by) T name(T x, T y) { static T (*real)(T, T); if (!real) real = (T(*)(T, T))dlsym(RTLD_NEXT, #name); return by(real(x, y), pick(x, y)); }
#define ONE(f) ONE_(double, f, nudge) ONE_(float, f##f, nudgef)
#define TWO(f) TWO_(double, f, nudge) TWO_(float, f##f, nudgef)
ONE(sin) ONE(cos) ONE(tan) ONE(exp) ONE(exp2) ONE(log) ONE(log2) ONE(log10) ONE(log1p) ONE(expm1) ONE(tanh) ONE(sinh) ONE(cosh)
ONE(atan) ONE(asin) ONE(acos) ONE(cbrt) TWO(pow) TWO(atan2) TWO(hypot)
void sincos(double x, double* s, double* c) { *s = sin(x); *c = cos(x); }
void sincosf(float x, float* s, float* c) { *s = sinf(x); *c = cosf(x); }
