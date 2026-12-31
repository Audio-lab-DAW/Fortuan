// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see frames.h.
#include "timing/frames.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "../../dsp/al_fft.h"

namespace fn::timing {
namespace {

// the sung note of every frame (YIN on the sound at about 12 kHz, 75 Hz to 1.1 kHz)
void pitchInto(Frames& f, const float* L, const float* R, size_t n, double sr) {
  const int every = std::max(1, (int)std::lround(sr / 12000)), W = 512;
  const double sr2 = sr / every;
  std::vector<float> x(n / (size_t)every);
  for (size_t i = 0; i < x.size(); ++i) {
    float s = 0;
    for (int k = 0; k < every; ++k) s += L[i * (size_t)every + (size_t)k] + R[i * (size_t)every + (size_t)k];
    x[i] = s * .5f / (float)every;
  }
  const int t0 = std::max(2, (int)(sr2 / 1100)), t1 = std::min(W - 2, (int)(sr2 / 75));
  al::dsp::RealFft<float> fft(4 * W);
  std::vector<float> a(4 * W), b(4 * W), d((size_t)W);
  std::vector<std::complex<float>> A(2 * W + 1), B(2 * W + 1);
  const int N = f.n(), step = std::max(1, (int)std::lround(0.01 / f.hop));  // a note every 10 ms is enough
  float top = -100;
  for (float l : f.level) top = std::max(top, l);
  std::vector<float> p((size_t)N, 0.f);
  for (int i = 0; i < N; i += step) {
    if (f.level[(size_t)i] < top - 40) continue;
    const long s0 = std::lround(i * f.hop * sr2) - W;
    auto at = [&](long q) { return q < 0 || q >= (long)x.size() ? 0.f : x[(size_t)q]; };
    std::fill(a.begin(), a.end(), 0.f);
    std::fill(b.begin(), b.end(), 0.f);
    double e0 = 0, e1 = 0;
    for (int k = 0; k < W; ++k) { a[(size_t)k] = at(s0 + k); e0 += a[(size_t)k] * a[(size_t)k]; }
    for (int k = 0; k < 2 * W; ++k) b[(size_t)k] = at(s0 + k);
    if (e0 < 1e-9) continue;
    fft.forward(a.data(), A.data());
    fft.forward(b.data(), B.data());
    for (size_t k = 0; k < A.size(); ++k) A[k] = std::conj(A[k]) * B[k];
    fft.inverse(A.data(), a.data());
    // the inverse is scaled by its value at 0, which is the energy itself
    const double g = a[0] != 0 ? e0 / a[0] : 0;
    e1 = e0;
    double sum = 0, low = 1;
    int best = 0;
    d[0] = 1;
    for (int t = 1; t <= t1 + 1 && t < W; ++t) {
      e1 += (double)b[(size_t)(t + W - 1)] * b[(size_t)(t + W - 1)] - (double)b[(size_t)(t - 1)] * b[(size_t)(t - 1)];
      const double v = std::max(0.0, e0 + e1 - 2 * g * a[(size_t)t]);
      sum += v;
      d[(size_t)t] = sum > 0 ? (float)(v * t / sum) : 1.f;
    }
    for (int t = t0; t <= t1; ++t) {
      if (d[(size_t)t] < .15f) { while (t < t1 && d[(size_t)t + 1] < d[(size_t)t]) ++t; best = t; low = d[(size_t)t]; break; }
      if (d[(size_t)t] < low) { low = d[(size_t)t]; best = t; }
    }
    if (!best || low > .3) continue;
    const double u = d[(size_t)best - 1], v = d[(size_t)best], w = d[(size_t)best + 1], q = u + w - 2 * v, t = best + (q > 1e-9 ? std::clamp((u - w) / (2 * q), -.5, .5) : 0);
    p[(size_t)i] = (float)(69 + 12 * std::log2(sr2 / t / 440));
  }
  // the middle of five: a slip by an octave for a moment is no note
  f.pitch.assign((size_t)N, 0.f);
  for (int i = 0; i < N; i += step) {
    float m[8];
    int c = 0;
    for (int k = -3; k <= 3; ++k) if (const int q = i + k * step; q >= 0 && q < N && p[(size_t)q] > 0) m[c++] = p[(size_t)q];
    if (p[(size_t)i] <= 0 || c < 4) continue;
    std::sort(m, m + c);
    for (int k = 0; k < step && i + k < N; ++k) f.pitch[(size_t)(i + k)] = m[c / 2];
  }
}

}  // namespace

Frames framesOf(const float* L, const float* R, size_t n, double sr, double hop, bool voice) {
  Frames f;
  f.hop = hop;
  if (!L || !n || sr <= 0) return f;
  if (!R) R = L;
  size_t N = 256;
  while (N < sr * 0.02) N *= 2;  // 21 ms at 48 kHz
  al::dsp::RealFft<float> fft(N);
  std::vector<float> w(N), x(N);
  std::vector<std::complex<float>> X(N / 2 + 1);
  for (size_t i = 0; i < N; ++i) w[i] = 0.5f - 0.5f * std::cos(6.2831853f * (float)i / (float)N);
  std::vector<size_t> edge(Frames::kBands + 1);
  for (int b = 0; b <= Frames::kBands; ++b) {
    const double hz = 80 * std::pow(100.0, (double)b / Frames::kBands);
    edge[(size_t)b] = std::min(N / 2, (size_t)std::lround(hz * (double)N / sr));
    if (b && edge[(size_t)b] <= edge[(size_t)b - 1]) edge[(size_t)b] = std::min(N / 2, edge[(size_t)b - 1] + 1);
  }
  edge[0] = 1;  // a kick or a low bass note is in the lowest band too
  const int count = (int)((double)n / sr / hop) + 1;
  f.band.resize((size_t)count * Frames::kBands);
  f.level.resize((size_t)count);
  if (voice) f.air.resize((size_t)count);
  const size_t air0 = std::min(N / 2, (size_t)std::lround(4500 * (double)N / sr)), air1 = std::min(N / 2, (size_t)std::lround(16000 * (double)N / sr));
  const float g = 4.f / ((float)N * (float)N);
  for (int k = 0; k < count; ++k) {
    const long a = std::lround(k * hop * sr) - (long)N / 2;
    for (size_t i = 0; i < N; ++i) {
      const long q = a + (long)i;
      x[i] = q < 0 || q >= (long)n ? 0.f : (L[q] + R[q]) * 0.5f * w[i];
    }
    fft.forward(x.data(), X.data());
    float all = 0;
    for (int b = 0; b < Frames::kBands; ++b) {
      float e = 0;
      for (size_t i = edge[(size_t)b]; i < edge[(size_t)b + 1]; ++i) e += al::dsp::power(X[i]);
      all += e;
      f.band[(size_t)k * Frames::kBands + (size_t)b] = 10.f * std::log10(e * g + 1e-10f);
    }
    f.level[(size_t)k] = 10.f * std::log10(all * g + 1e-10f);
    if (voice) {
      float e = 0;
      for (size_t i = air0; i < air1; ++i) e += al::dsp::power(X[i]);
      f.air[(size_t)k] = 10.f * std::log10(e * g + 1e-10f);
    }
  }
  if (voice) pitchInto(f, L, R, n, sr);
  return f;
}

}  // namespace fn::timing
