// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The effects on the Push's dials (perform/macros.*), offline.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "perform/macros.h"

using namespace fn::perform;
static int bad = 0, all = 0;
static void check(bool ok, const std::string& what) { ++all; if (!ok) { ++bad; std::printf("FAILED %s\n", what.c_str()); } }

static constexpr double R = 44100, BPM = 120, FPB = R * 60 / BPM;  // 22050 frames a beat
using Wave = std::vector<float>;
static Wave make(double beats, const std::function<double(int)>& f) { Wave w((size_t)(beats * FPB)); for (size_t i = 0; i < w.size(); ++i) w[i] = (float)f((int)i); return w; }
static void run(Macros& m, Wave& l, Wave& r, double from, double to, double rate = R, int block = 96) {
  const int a = (int)(from * FPB), e = std::min((int)l.size(), (int)(to * FPB));
  for (int i = a; i < e; i += block) m.run(&l[(size_t)i], &r[(size_t)i], std::min(block, e - i), i / FPB, BPM, rate);
}
static double loud(const Wave& w, double from, double to) { double s = 0; const size_t a = (size_t)(from * FPB), e = std::min(w.size(), (size_t)(to * FPB)); for (size_t i = a; i < e; ++i) s += w[i] * w[i]; return std::sqrt(s / std::max<size_t>(1, e - a)); }
static double bend(const Wave& w, double from, double to) { double d = 0; for (size_t i = (size_t)(from * FPB) + 2; i < std::min(w.size(), (size_t)(to * FPB)); ++i) d = std::max(d, (double)std::fabs(w[i] - 2 * w[i - 1] + w[i - 2])); return d; }
static double hertz(const Wave& w, double from, double to) { int n = 0; const size_t a = (size_t)(from * FPB), e = (size_t)(to * FPB); for (size_t i = a + 1; i < e; ++i) n += w[i - 1] < 0 && w[i] >= 0; return n / ((e - a) / R); }

int main() {
  const Wave tones = make(48, [](int i) { return .25 * std::sin(i * 2 * M_PI * 196 / R) + .2 * std::sin(i * 2 * M_PI * 311 / R); });
  const double calm = bend(tones, 0, 48);
  for (int k = 0; k < kMacros; ++k) {
    const auto m = (Macro)k;
    const std::string n = macroName(m);
    for (float v : {.05f, .3f, .6f, 1.f}) {
      Macros x; x.make();
      Wave l = tones, r = tones;
      run(x, l, r, 0, 8);
      check(l == Wave(tones) && x.resting(), n + ": off, nothing is touched");
      x.amount(m, v); x.on(m, true);
      run(x, l, r, 8, 24.37);
      x.on(m, false);
      run(x, l, r, 24.37, 48);
      check(std::all_of(l.begin(), l.end(), [](float s) { return std::isfinite(s) && std::fabs(s) < 1.6f; }), n + ": stays finite and in bounds");
      if (m == Macro::Vary) check(l == tones, "Vary: no sound of its own");
      if (m != Macro::Echo && m != Macro::Reverb) {
        bool back = true;
        for (size_t i = (size_t)(24.5 * FPB); i < l.size(); ++i) back &= l[i] == tones[i];
        check(back && x.resting(), n + ": off again, exactly the sound that came in");
      }
      if (m != Macro::Drive && m != Macro::Crush && m != Macro::Build) check(std::max(bend(l, 0, 48), bend(r, 0, 48)) < calm + .02, n + ": no clicks at " + std::to_string(v) + ", " + std::to_string(bend(l, 0, 48)) + " (dry " + std::to_string(calm) + ")");
    }
  }
  for (auto m : {Macro::Echo, Macro::Reverb}) {  // the tail ends, and then the sound is untouched again
    Macros x; x.make();
    Wave l = make(80, [&](int i) { return i < 4 * FPB ? tones[(size_t)i] : 0; }), r = l;
    x.amount(m, .6f); x.on(m, true);
    run(x, l, r, 0, 4);
    x.on(m, false);
    run(x, l, r, 4, 80);
    check(loud(l, 4.2, 5) > 1e-4, std::string(macroName(m)) + ": rings on after it is off");
    check(x.resting(), std::string(macroName(m)) + ": and ends");
  }
  {
    Macros x; x.make();
    Wave l(tones.size()), r;
    for (size_t i = 0; i < l.size(); ++i) l[i] = (float)(std::sin(i * i * 1e-7) * .4);  // never the same twice
    const Wave in = l;
    r = l;
    x.amount(Macro::Stutter, .5f); x.on(Macro::Stutter, true);
    run(x, l, r, 0, 8);
    const size_t q = (size_t)std::llround(.25 * FPB), at = (size_t)(4 * FPB) + 300;
    bool same = true;
    for (size_t i = 0; i < 4000; ++i) same &= std::fabs(l[at + i + q] - in[at + i]) < 1e-5f && std::fabs(l[at + i + 3 * q] - in[at + i]) < 1e-5f;
    check(same, "Stutter: the first quarter of the beat comes four times");
  }
  {
    Macros x; x.make();
    Wave l(tones.size()), r;
    l[(size_t)(4 * FPB)] = 1;
    r = l;
    x.amount(Macro::Echo, .5f); x.on(Macro::Echo, true);
    run(x, l, r, 0, 12);
    size_t best = (size_t)(4.1 * FPB);
    for (size_t i = best; i < (size_t)(5.3 * FPB); ++i) if (std::fabs(l[i]) > std::fabs(l[best])) best = i;
    check(std::abs((long)best - std::lround(4.75 * FPB)) < 20, "Echo: three quarters of a beat later");
  }
  {
    Macros x; x.make();
    Wave l = tones, r = tones;
    x.amount(Macro::Gate, 1); x.on(Macro::Gate, true);
    run(x, l, r, 0, 16);
    bool ok = true;
    for (int s = 16; s < 48; ++s) {
      const double a = loud(l, s * .25 + .1, s * .25 + .24);
      ok &= macroLight(Macro::Gate, s * .25 + .15, 1) > .5f ? a > .1 : a < .002;
    }
    check(ok, "Gate: the sound is open when the light is on");
  }
  for (auto [v, st] : {std::pair{0.f, -12}, {1.f, 12}, {.8333f, 7}}) {
    Macros x; x.make();
    Wave l = make(24, [](int i) { return .4 * std::sin(i * 2 * M_PI * 440 / R); }), r = l;
    x.amount(Macro::Pitch, v); x.on(Macro::Pitch, true);
    run(x, l, r, 0, 24);
    const double want = 440 * std::pow(2, st / 12.), got = hertz(l, 4, 24);
    check(std::fabs(got / want - 1) < .03, "Pitch: " + std::to_string(st) + " half steps, " + std::to_string(got) + " Hz for " + std::to_string(want));
  }
  {
    Macros x; x.make();
    Wave l = tones, r = tones;
    for (int k = 0; k < kMacros; ++k) { x.on((Macro)k, true); x.amount((Macro)k, 1); }
    const auto t = std::chrono::steady_clock::now();
    run(x, l, r, 0, 48, 192000, 512);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    std::printf("all sixteen: %.1f %% of one core at 44.1 kHz\n", ms / (l.size() / R * 1000) * 100);
    check(std::all_of(l.begin(), l.end(), [](float s) { return std::isfinite(s) && std::fabs(s) < 4; }), "all at once, at 192 kHz: finite");
  }
  for (int k = 0; k < kMacros; ++k) {  // few messages: the Push flickers when lights are streamed
    int most = 0;
    for (float v : {.05f, .3f, .6f, 1.f}) {
      int n = 0, was = -1;
      for (int i = 0; i < 32 * 96; ++i) {
        const float x = macroLight((Macro)k, 8 + i / 96., v);
        check(x >= 0 && x <= 1.001f, std::string(macroName((Macro)k)) + ": light in bounds");
        const int s = (int)std::lround(x * 12);
        n += s != was; was = s;
      }
      most = std::max(most, n);
    }
    check(most / 32. <= 8, std::string(macroName((Macro)k)) + ": " + std::to_string(most / 32.) + " light changes a beat");
  }
  std::printf("%d checks, %d failed\n", all, bad);
  return bad ? 1 : 0;
}
