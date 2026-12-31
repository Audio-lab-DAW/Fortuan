// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: the effects on the dials (see macros.h).
#include "perform/macros.h"

#include <algorithm>
#include <cmath>

namespace fn::perform {

static constexpr double kPi = 3.14159265358979323846;
static double part(double x) { return x - std::floor(x); }
static double chance(double n) { return part(std::sin(n * 12.9898) * 43758.5453); }
static constexpr int kGate[16] = {1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 0};
static constexpr double kSlow[8] = {0, .25, .5, .8, 1.2, 1.75, 2.5, 3.4};

const char* macroName(Macro m) {
  static const char* n[] = {"Stutter", "Filter", "Gate", "Echo", "Pump", "Reverb", "Slow", "Reverse", "Swing", "Pitch", "Drive", "Crush", "Vary", "Width", "Build", "Freeze"};
  return n[(int)m & 15];
}
bool macroMiddle(Macro m) { return m == Macro::Filter || m == Macro::Pitch; }
double macroSlice(float v) { return v < .35f ? .5 : v < .7f ? .25 : .125; }
int macroHalfSteps(float v) {
  static constexpr int s[] = {-12, -7, -5, 0, 5, 7, 12};
  return s[std::clamp((int)std::lround(v * 6), 0, 6)];
}
static double buildRate(double a) { return a < 4 ? 1 : a < 6 ? .5 : .25; }

float macroLight(Macro m, double beat, float v) {
  using M = Macro;
  const double b = std::floor(beat * 24 + 1e-6) / 24, slow = std::floor(beat * 8 + 1e-6) / 8;
  switch (m) {
    case M::Stutter: { const double r = std::max(.25, macroSlice(v)); return part(b / r) < .5 ? 1.f : 0.f; }
    case M::Gate: return kGate[(int64_t)std::floor(b * 4) & 15] ? 1.f : v > .5f ? 0.f : .3f;
    case M::Pump: { const double a = part(b); return a < .12 + .3 * v ? 0.f : a < .3 + .45 * v ? .3f : 1.f; }
    case M::Slow: {
      const double a = b - std::floor(b / 4) * 4;
      int i = 7;
      while (i && kSlow[i] > a + 1e-9) --i;
      return a - kSlow[i] < .12 + .03 * i + .1 * v ? 1.f : i > 4 ? .3f : 0.f;
    }
    case M::Swing: { const double a = part(b), on = .5 + v * .25; return a < .2 || (a >= on && a < on + .14) ? 1.f : .3f; }
    case M::Drive: return chance(std::floor(b * 4)) < v * .55 ? .3f : 1.f;
    case M::Vary: case M::Freeze: return 1;
    case M::Build: { const double a = b - std::floor(b / 8) * 8; return part(a / buildRate(a)) < .5 ? 1.f : 0.f; }
    case M::Filter: { const double o = v < .5f ? 2. * v : 1; return (float)(.1 + .9 * o * (.82 + .18 * std::cos(slow * kPi))); }
    case M::Echo: { const double a = slow - std::floor(slow / 4) * 4, i = std::floor(a / .75); return a - i * .75 < .3 ? (float)std::pow(.35 + .5 * v, i) : 0.f; }
    case M::Reverb: return (float)std::exp(-(slow - std::floor(slow / 4) * 4) / (.25 + 1.6 * v));
    case M::Reverse: { const double a = (slow - std::floor(slow / 2) * 2) / 1.75; return a < 1 ? (float)std::pow(a, 3 - 1.6 * v) : 0.f; }
    case M::Pitch: return (float)(.25 + .75 * v * (.55 + .45 * (double)((int64_t)std::floor(slow * 2) & 3) / 3));
    case M::Crush: { const double s = v > .5f ? 2 : 4, q = std::floor(slow * s) / s, k = 5 - 3 * v; return (float)std::clamp(std::round((.5 + .5 * std::sin(q * 2.4)) * k) / k, 0., 1.); }
    case M::Width: return (float)(.25 + .75 * std::fabs(std::cos(std::floor(slow * 4) / 4 * kPi / 2)));
  }
  return 0;
}

void Macros::make() {
  if (!fPast.empty()) return;
  fPast.resize(kPast * 2); fEcho.resize(kEcho * 2); fRoom.resize(kRoom * 8);
}

void Macros::silence() {
  begin(fRate);
  fKnown = fW;
}
void Macros::begin(double rate) {
  fRate = rate;
  fClean = fW;
  fWet = {}; fFilter = {}; fRise = {}; fEchoLow = {}; fRoomLow = {}; fDriveX = {}; fKeep = {}; fSwing = fSlow = fStutter = {};
  fGate = fPump = 1; fDelay = 0; fTail = 0; fKept = 1; fBefore = -1; fSpin = 0; fNoise = 0;
}

Macros::Two Macros::back(double d) const {
  const double p = (double)fW - std::clamp(d, 0., (double)kPast - 4);
  const int64_t i = (int64_t)std::floor(p);
  const float t = (float)(p - (double)i);
  const Two a = at(i), b = i < fW ? at(i + 1) : a;
  return {a.l + (b.l - a.l) * t, a.r + (b.r - a.r) * t};
}

void Macros::run(float* l, float* r, int n, double beat, double bpm, double rate, bool hush) {
  using M = Macro;
  if (n <= 0 || !(rate > 0) || !(bpm > 0) || fPast.empty()) return;
  if (rate != fRate) { begin(rate); fKnown = fW; }
  std::array<float, kMacros> want{}, v{};
  bool any = false;
  for (int i = 0; i < kMacros; ++i) {
    const auto m = (M)i;
    v[(size_t)i] = amount(m);
    const bool idle = m == M::Vary || (macroMiddle(m) ? (m == M::Pitch ? macroHalfSteps(v[(size_t)i]) == 0 : std::fabs(v[(size_t)i] - .5f) < .015f) : v[(size_t)i] < .01f);
    want[(size_t)i] = on(m) && !idle && !hush ? 1.f : 0.f;
    if (fWet[(size_t)i] <= 0) fV[(size_t)i] = v[(size_t)i];  // starts where the dial stands
    any |= want[(size_t)i] > 0 || fWet[(size_t)i] > 0;
  }
  any |= fTail > 1e-5f;
  fRests = !any;
  const double step = bpm / 60 / rate, fpb = 1 / step;
  const float glide = (float)(1 / (.004 * rate)), ease = 1 - std::exp((float)(-1 / (.012 * rate))), quick = 1 - std::exp((float)(-1 / (.0013 * rate))), hop = (float)(1 / (.002 * rate));
  auto wet = [&](M m) { return fWet[(size_t)m]; };
  auto val = [&](M m) { return fV[(size_t)m]; };
  auto edge = [&](double done, double len) {  // 0..1..0 over a piece, so its ends do not click
    const double f = .0015 * rate;
    return (float)std::clamp(std::min(done / f, (len - done) / f), 0., 1.);
  };
  const double roomLen[8] = {.0297, .0371, .0411, .0437, .0533, .0617, .0683, .0757};
  int roomAt[8];
  float roomBack[8];
  for (int k = 0; k < 8; ++k) {
    roomAt[k] = std::min((int)kRoom - 2, (int)(roomLen[k] * rate));
    // a tail as long as its light: that falls to 1/e in .25 + 1.6 v beats
    roomBack[k] = (float)std::exp(-roomAt[k] / ((.25 + 1.6 * v[(size_t)M::Reverb]) * fpb));
  }

  for (int i = 0; i < n; ++i, ++fW) {
    double b = beat + i * step;
    const size_t w = (size_t)fW & (kPast - 1);
    fPast[w * 2] = l[i]; fPast[w * 2 + 1] = r[i];
    // a new beat, two, four, an off beat. A jump back (a new start) counts as one, too
    if (b < fBefore && b > fBefore - .25) b = fBefore;  // the clock follows a hand: it may step back a little, a beat does not come twice
    if (fBefore < 0 || b < fBefore) fCell = fCell2 = fCell4 = fHalf = fW;
    else {
      if (std::floor(b) != std::floor(fBefore)) fCell = fW;
      if (std::floor(b / 2) != std::floor(fBefore / 2)) fCell2 = fW;
      if (std::floor(b / 4) != std::floor(fBefore / 4)) fCell4 = fW;
      if (std::floor(b + .5) != std::floor(fBefore + .5)) fHalf = fW;
    }
    fBefore = b;
    if (!any) { fClean = fW + 1; continue; }
    if (fWet[(size_t)M::Freeze] <= 0 && want[(size_t)M::Freeze] > 0) fHold = fW;
    for (size_t k = 0; k < kMacros; ++k) {
      fWet[k] = want[k] > fWet[k] ? std::min(1.f, fWet[k] + glide) : std::max(0.f, want[k] > 0 ? fWet[k] : fWet[k] - glide);
      fV[k] += (v[k] - fV[k]) * ease;
    }
    float x = l[i], y = r[i];
    auto blend = [&](Two t, float a) { x += (t.l - x) * a; y += (t.r - y) * a; };

    // ---- the ones that read what was just heard
    // Swing, Slow and Stutter hear it `lag` frames late; where that jumps, the old place fades into the new one
    auto late = [&](Jump& j, double lag, bool jump) {
      if (j.lag < 0) j.lag = lag;
      if (jump || std::fabs(lag - j.lag) > 64) { j.old = j.lag; j.left = 1; }
      j.lag = lag;
      Two t = back(lag);
      if (j.left > 0) {
        const Two o = back(j.old);
        const float q = (float)(.5 - .5 * std::cos(kPi * j.left));
        t.l += (o.l - t.l) * q; t.r += (o.r - t.r) * q;
        j.left -= hop;
      }
      return t;
    };
    if (const float a = wet(M::Swing); a > 0) {  // the second eighth comes later; the first fades into the gap
      const bool second = part(b) >= .5;
      const double off = .25 * val(M::Swing) * fpb, in = (double)(fW - fHalf);
      const float e = second && in < off ? (float)std::max(1 - in / off, 1 - (off - in) / (.004 * rate)) : 1.f;
      const Two t = late(fSwing, second ? off : 0, fW == fHalf || fW == fCell);
      blend({t.l * e, t.r * e}, a);
    } else fSwing = {};
    if (const float a = wet(M::Slow); a > 0) {  // a tape that slows down over four beats, then is back in time
      const double u = (double)(fW - fCell4) / fpb;
      blend(late(fSlow, val(M::Slow) * u * u / 8 * fpb, fW == fCell4), a);
    } else fSlow = {};
    if (const float a = wet(M::Stutter); a > 0) {
      const int64_t len = std::max<int64_t>(8, std::llround(macroSlice(v[(size_t)M::Stutter]) * fpb)), c = fW - fCell;
      const int64_t piece = std::min(c / len, (int64_t)std::lround(1 / macroSlice(v[(size_t)M::Stutter])) - 1);  // the last one may be a frame longer
      blend(late(fStutter, (double)(piece * len), c == piece * len), a);
    } else fStutter = {};
    if (const float a = wet(M::Reverse); a > 0) {  // the two beats before, backwards
      const int64_t c = fW - fCell2;
      const float e = edge((double)c, 2 * fpb);
      const Two t = at(fCell2 - c - 1);
      blend({t.l * e, t.r * e}, a * val(M::Reverse));
    }
    if (const float a = wet(M::Freeze); a > 0) {  // two pieces of the held moment that take turns
      const double g = .11 * rate, p = (double)(fW - fHold) / g;
      Two s{};
      for (int k = 0; k < 2; ++k) {
        const double q = p + k * .5, id = std::floor(q), u = q - id, win = .5 - .5 * std::cos(2 * kPi * u);
        const Two t = back((double)(fW - fHold) + g * (1 + 1.2 * chance(id * 2 + k) - u));
        s.l += t.l * (float)win; s.r += t.r * (float)win;
      }
      blend(s, a * val(M::Freeze));
    }
    if (const float a = wet(M::Pitch); a > 0) {
      const double up = std::pow(2, macroHalfSteps(v[(size_t)M::Pitch]) / 12.), win = .06 * rate;
      fSpin += (1 - up) / win;
      fSpin -= std::floor(fSpin);
      Two s{};
      for (int k = 0; k < 2; ++k) {
        const double u = part(fSpin + k * .5), g = std::sin(kPi * u);
        const Two t = back(u * win + 2);
        s.l += t.l * (float)(g * g); s.r += t.r * (float)(g * g);
      }
      blend(s, a);
    }

    // ---- loudness in time
    {
      const float open = kGate[(int64_t)std::floor(b * 4) & 15] ? 1.f : 1 - val(M::Gate);
      fGate += (open - fGate) * quick;
      const float dip = val(M::Pump) * (float)std::max(0., 1 - part(b) * 1.8);
      fPump += (1 - dip - fPump) * quick;
      const float gate = 1 + (fGate - 1) * wet(M::Gate), pump = 1 + (fPump - 1) * wet(M::Pump);
      x *= gate * pump; y *= gate * pump;
    }

    // ---- tone
    {
      const float a = wet(M::Drive);
      const double k = 1 + 15. * val(M::Drive) * val(M::Drive);
      double in[2] = {x * k, y * k};
      for (size_t c = 0; c < 2; ++c) {  // tanh over the way between two frames, which keeps mirrored tones down
        auto soft = [](double q) { q = std::fabs(q); return q + std::log1p(std::exp(-2 * q)) - .6931471805599453; };
        const double before = fDriveX[c], d = in[c] - before;
        if (a > 0) {
          const double out = std::fabs(d) < 1e-4 ? std::tanh((in[c] + before) / 2) : (soft(in[c]) - soft(before)) / d;
          float& s = c ? y : x;
          s += ((float)(out / std::sqrt(k)) - s) * a;
        }
        fDriveX[c] = in[c];
      }
    }
    if (const float a = wet(M::Crush); a > 0) {
      const float every = (1 + 28 * val(M::Crush) * val(M::Crush)) * (float)(rate / 48000), grid = std::exp2(11 - 8 * val(M::Crush));
      if ((fKept += 1) >= every) { fKept = std::fmod(fKept, every); fKeep = {std::round(x * grid) / grid, std::round(y * grid) / grid}; }
      blend({fKeep[0], fKeep[1]}, a);
    }
    auto svf = [&](Svf& s, float in, double hz, bool high) {
      const float g = std::tan((float)(kPi * std::min(hz, rate * .45) / rate)), k = 1.1f, d = 1 / (1 + g * (g + k));
      const float hp = (in - (g + k) * s.a - s.b) * d, bp = g * hp + s.a, lp = g * bp + s.b;
      s.a = g * hp + bp; s.b = g * bp + lp;
      return high ? hp : lp;
    };
    if (const float a = wet(M::Filter); a > 0) {  // below the middle it closes from above, over it from below
      const float d = val(M::Filter);
      const bool high = d > .5f;
      const double hz = high ? 20 * std::pow(200., 2 * d - 1) : 120 * std::pow(20000 / 120., 2 * d);
      blend({svf(fFilter[0], x, hz, high), svf(fFilter[1], y, hz, high)}, a);
    } else fFilter = {};
    if (const float a = wet(M::Width); a > 0) {
      const Two t = back(.011 * rate);
      const float mid = (x + y) / 2, side = (x - y) / 2 * (1 + 1.4f * val(M::Width) * a) + (t.l + t.r) / 2 * .35f * val(M::Width) * a;
      x = mid + side; y = mid - side;
    }
    if (const float a = wet(M::Build); a > 0) {  // eight beats: the low end goes, a noise comes in time with the light
      const double c = b - std::floor(b / 8) * 8, u = c / 8 * val(M::Build);
      blend({svf(fRise[0], x, 20 * std::pow(60., u), true), svf(fRise[1], y, 20 * std::pow(60., u), true)}, a);
      fSeed = fSeed * 1664525u + 1013904223u;
      const float white = (float)(int32_t)fSeed / 2147483648.f, h = white - fNoise;
      fNoise = white;
      const double p = part(c / buildRate(c));
      const float hiss = h * a * (float)(.07 * u * u * std::exp(-p * 3) * std::min(1., p * buildRate(c) * fpb / (.002 * rate)));
      x += hiss; y += hiss;
    } else fRise = {};

    // ---- space. Both ring out by themselves after they are switched off
    float loud = 0;
    {
      const float a = wet(M::Echo), again = .35f + .5f * val(M::Echo);
      const float away = (float)std::min((double)kEcho - 4, .75 * fpb);
      if (fDelay <= 0) fDelay = away;
      fDelay += (away - fDelay) * .0002f;  // the tempo moves: like a tape
      const double p = (double)fW - fDelay;
      const int64_t j = (int64_t)std::floor(p);
      const float t = (float)(p - (double)j);
      auto tap = [&](size_t c) { if (j < fClean) return 0.f; const float q = fEcho[((size_t)j & (kEcho - 1)) * 2 + c]; return q + (fEcho[((size_t)(j + 1) & (kEcho - 1)) * 2 + c] - q) * t; };
      const float el = tap(0), er = tap(1), low = (float)(1 - std::exp(-2 * kPi * 5500 / rate));
      fEchoLow[0] += (el - fEchoLow[0]) * low; fEchoLow[1] += (er - fEchoLow[1]) * low;
      const size_t q = ((size_t)fW & (kEcho - 1)) * 2;
      const float send = a * val(M::Echo) * .8f;
      fEcho[q] = x * send + fEchoLow[0] * again; fEcho[q + 1] = y * send + fEchoLow[1] * again;
      x += el; y += er;
      loud = std::max({std::fabs(fEcho[q]), std::fabs(fEcho[q + 1])});
    }
    {
      const float send = wet(M::Reverb) * val(M::Reverb) * .35f;
      float o[8], sum = 0;
      const float damp = (float)(1 - std::exp(-2 * kPi * 6000 / rate));
      for (size_t k = 0; k < 8; ++k) {
        const float q = fW - roomAt[k] < fClean ? 0.f : fRoom[(((size_t)(fW - roomAt[k])) & (kRoom - 1)) * 8 + k];
        fRoomLow[k] += (q - fRoomLow[k]) * damp;
        o[k] = fRoomLow[k] * roomBack[k];
        sum += o[k];
      }
      const size_t q = ((size_t)fW & (kRoom - 1)) * 8;
      for (size_t k = 0; k < 8; ++k) {  // every line hears all others: 1 - 2/8 of the sum
        const float z = o[k] - sum * .25f + (k & 1 ? y : x) * send;
        fRoom[q + k] = z;
        loud = std::max(loud, std::fabs(z));
      }
      x += o[0] - o[2] + o[4] - o[6]; y += o[1] - o[3] + o[5] - o[7];
    }
    fTail = std::max(loud, fTail * (float)std::exp(-1 / (1.5 * rate)));
    l[i] = x; r[i] = y;
  }
  if (any && fTail <= 1e-5f) {  // gone: the rest of the tails would never be heard
    bool off = true;
    for (size_t k = 0; k < kMacros; ++k) off &= want[k] <= 0 && fWet[k] <= 0;
    if (off) { const auto t = fBefore; begin(fRate); fBefore = t; }
  }
}

}  // namespace fn::perform
