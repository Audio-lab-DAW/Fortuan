// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A sound and the same sound a quarter turn behind (90 degrees), for single-sideband frequency shifting: two chains of six
// all-passes each, whose outputs differ by a quarter turn from 10 Hz to 10 Hz below half the sample rate. The wrong sideband is
// 54 dB down or more. No latency to report. An elliptic polyphase pair after Valenzuela and Constantinides (1983), the halfband
// of al_halfband.h turned by a quarter of the sample rate; the coefficients are worked out for the sample rate.
#pragma once
#include "al_same.h"
#include <cmath>
#include "al_dsp_base.h"

namespace al {
namespace dsp {

struct Quadrature {
    static constexpr int N = 12;
    double c[N];
    struct Side { double x[N] = {}, y[N] = {}, late = 0; };   // each all-pass is of the second order: x and y keep two samples, by turns
    struct State { Side s[2]; int at = 0; };
    explicit Quadrature(double sr, double lowest = 10) {
        const double pi = 3.141592653589793, t = al::smath::tan((1 - 2 * lowest / sr) * pi / 4), k = t * t, r = al::smath::pow(1 - k * k, .25), e = .5 * (1 - r) / (1 + r);
        const double e4 = e * e * e * e, q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4))); const int o = 2 * N + 1;
        for (int j = 1; j <= N; j++) {
            double a = 0, b = .5;
            for (int i = 0; i < 40; i++) a += (i & 1 ? -1 : 1) * al::smath::pow(q, i * (i + 1)) * al::smath::sin((2 * i + 1) * j * pi / o);
            for (int i = 1; i < 40; i++) b += (i & 1 ? -1 : 1) * al::smath::pow(q, i * i) * al::smath::cos(2 * i * j * pi / o);
            const double w = a * al::smath::pow(q, .25) / b, v = w * w, x = std::sqrt((1 - v * k) * (1 - v / k)) / (1 + v);
            c[j - 1] = (1 - x) / (1 + x);
        }
    }
    // re: the sound, im: a quarter turn behind it
    void tick(State& s, double in, double& re, double& im) const {
        Side& z = s.s[s.at]; s.at ^= 1;   // the states of two samples ago
        const double before = s.s[s.at].late; z.late = in;
        double a = in, b = before;
        for (int i = 0; i < N; i += 2) {
            double o = c[i] * (a + z.y[i]) - z.x[i]; z.x[i] = a; z.y[i] = o; a = o;
            o = c[i + 1] * (b + z.y[i + 1]) - z.x[i + 1]; z.x[i + 1] = b; z.y[i + 1] = o; b = o;
        }
        re = a; im = b;
    }
    static void flushAll(State& s) { for (Side& z : s.s) for (int i = 0; i < N; i++) { z.x[i] = flush(z.x[i]); z.y[i] = flush(z.y[i]); } }
};

}  // namespace dsp
}  // namespace al
