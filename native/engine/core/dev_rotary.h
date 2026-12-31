// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Chorus as a rotary speaker (30 Dec 2026): the wooden cabinet of an organ, with a horn for the highs that turns above a drum for the
// lows, and two microphones before it. No recording and no maker's circuit is in it, only what turning does:
//   the horn's mouth comes nearer and goes away: later and earlier by up to a millisecond (its pitch bends), louder and brighter towards you
//   the drum turns the other way and mostly breathes, its lows hardly bend
//   Speed goes from slow (0) to fast (100). Neither wheel gets there at once: the light horn in about a second, the heavy drum in four
//   Drive is the valve before the speakers; Width how far the microphones stand apart (0: one microphone)
// Both sides go in as one, as in the cabinet. No delay to report: the shortest way is the sound itself.
#pragma once
#include <cmath>
#include <vector>
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_fracdelay.h"
#include "device.h"

namespace al {
namespace mod {

inline double logCosh(double x) { const double a = std::fabs(x); return a + std::log1p(std::exp(-2 * a)) - .6931471805599453; }   // what tanh adds up to
struct Rotary {
    static constexpr double TAU2 = 6.283185307179586;
    double sr; int M = 512, mask = 511, w = 0; std::vector<float> hi, lo; const dsp::FracKernel& K;
    struct Bq { double c[5] = {1, 0, 0, 0, 0}, z1 = 0, z2 = 0; double run(double x) { const double y = c[0] * x + z1; z1 = c[1] * x - c[3] * y + z2; z2 = c[2] * x - c[4] * y; return y; } void tiny() { if (std::fabs(z1) < 1e-30) z1 = 0; if (std::fabs(z2) < 1e-30) z2 = 0; } };
    Bq lp[2], hp[2], horn;            // the split at 800 Hz, 24 dB per octave; the horn's own top end
    double ph = 0, pd = .3, vh = 0, vd = 0, dark[2] = {0, 0}, far_[2] = {0, 0}, x0 = 0, F0 = 0;
    double drive = 0, wide = 0, mix = 0; bool first = true;
    double top = 0; float told = 0; int cnt = 0; uint32_t seq = 0;
    explicit Rotary(double rate) : sr(rate), K(dsp::FracKernel::get()) {
        while (M < (int)(sr * .006) + 32) M <<= 1;
        mask = M - 1; hi.assign((size_t)M, 0.f); lo.assign((size_t)M, 0.f);
        for (auto& q : lp) dsp::Biquad::lowpass(800, .7071067811865476, sr).coefs(q.c);
        for (auto& q : hp) dsp::Biquad::highpass(800, .7071067811865476, sr).coefs(q.c);
        dsp::Biquad::lowpass(std::min(7500., sr * .4), .6, sr).coefs(horn.c);
    }
    void rest() { std::fill(hi.begin(), hi.end(), 0.f); std::fill(lo.begin(), lo.end(), 0.f); for (auto& q : lp) q.z1 = q.z2 = 0; for (auto& q : hp) q.z1 = q.z2 = 0; horn.z1 = horn.z2 = dark[0] = dark[1] = far_[0] = far_[1] = x0 = F0 = 0; first = true; }
    static double turns(double speed, bool drum) { const double u = std::min(1., std::max(0., speed / 100)); return drum ? .66 * std::pow(5.7 / .66, u) : .8 * std::pow(6.7 / .8, u); }   // a second
    void run(const float* L, const float* R, float* oL, float* oR, int n, double speed, double warm, double width, double wet) {
        const double th = turns(speed, false), td = turns(speed, true);
        if (first) { vh = th; vd = td; drive = warm; wide = width; mix = wet; first = false; }
        const double ah = 1 - std::exp(-1 / (sr * (th > vh ? .33 : .5))), ad = 1 - std::exp(-1 / (sr * (td > vd ? 1.4 : 1.1))), a = 1 - std::exp(-1 / (sr * .02));
        const double cDark = 1 - std::exp(-TAU2 * 1400 / sr), ms = sr / 1000;
        for (int i = 0; i < n; i++) {
            vh += (th - vh) * ah; vd += (td - vd) * ad; drive += (warm - drive) * a; wide += (width - wide) * a; mix += (wet - mix) * a;
            ph += vh / sr; if (ph >= 1) ph -= 1;
            pd -= vd / sr; if (pd < 0) pd += 1;
            const double in = (L[i] + (R ? R[i] : L[i])) * .5, g = .5 + drive * .055;   // the valve, up to 15 dB into it
            const double u = in * g, Fx = logCosh(u), d = u - x0;
            const double v = (std::fabs(d) > 1e-5 ? (Fx - F0) / d : std::tanh(.5 * (u + x0))) * std::exp(.115129 * (1.7 - .05 * drive)) / (g * (1 - .0052 * drive)); x0 = u; F0 = Fx;
            lo[(size_t)w] = (float)lp[1].run(lp[0].run(v)); hi[(size_t)w] = (float)horn.run(hp[1].run(hp[0].run(v)));
            if (const double e = std::fabs(in); e > top) top = e;
            const double half = wide * .0025;   // each microphone up to a quarter turn from the middle
            for (int c = 0; c < 2; c++) {
                const double off = c ? half : -half, ch = std::cos(TAU2 * (ph + off)), cd = std::cos(TAU2 * (pd + off));
                const double y = dsp::fracRead(K, hi.data(), mask, w, (.05 + .42 * (1 - ch)) * ms);
                dark[c] += cDark * (y - dark[c]);
                const double face = .5 + .5 * ch, h = (dark[c] + (y - dark[c]) * (.3 + .7 * face)) * (.42 + .75 * face);
                // what the cabinet's back throws at the microphone: the horn's other side, later and softer
                const double b = dsp::fracRead(K, hi.data(), mask, w, (1.9 + .42 * (1 + ch)) * ms); far_[c] += cDark * (b - far_[c]);
                const double low = dsp::fracRead(K, lo.data(), mask, w, (.05 + .12 * (1 - cd)) * ms) * (.86 + .22 * cd);
                const double out = low + h + far_[c] * (.3 - .16 * face);
                (c ? oR : oL)[i] = (float)((c ? (R ? R[i] : L[i]) : L[i]) * (1 - mix) + out * mix);
            }
            w = (w + 1) & mask;
        }
        if ((cnt += n) >= 512) { cnt = 0; told = std::isfinite(top) ? (float)top : 0.f; top = 0; seq++; }
        if (n && !(std::isfinite(oL[n - 1]) && std::isfinite(oR[n - 1]))) { rest(); for (int i = 0; i < n; i++) oL[i] = oR[i] = 0; }
    }
    void tiny() { for (auto& q : lp) q.tiny(); for (auto& q : hp) q.tiny(); horn.tiny(); for (double* v : {&dark[0], &dark[1], &far_[0], &far_[1]}) if (std::fabs(*v) < 1e-30) *v = 0; }
};

}  // namespace mod
}  // namespace al
