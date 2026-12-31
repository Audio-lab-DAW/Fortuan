// The one plain biquad (task ONE, 22 Dec 2026): two poles, two zeros, transposed form, state in double, the RBJ cookbook
// shapes. For fixed filters in analysis, meters, exports and clip renders. A cutoff that moves while it plays: Svf
// (al_filters.h). A device that keeps its state its own way (two channels side by side, glided coefficients) takes the
// shape from here with coefs(). Chromium's ported nodes keep Chromium's (engine/core/biquad.h).
#pragma once
#include "al_dsp_base.h"
#include "al_same.h"

namespace al {
namespace dsp {

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
    void flushState() { z1 = flush(z1); z2 = flush(z2); }   // now and then, so a silent tail never runs on denormals
    void shape(const Biquad& s) { b0 = s.b0; b1 = s.b1; b2 = s.b2; a1 = s.a1; a2 = s.a2; }   // a new setting while it sounds: the state stays
    void coefs(double* o) const { o[0] = b0; o[1] = b1; o[2] = b2; o[3] = a1; o[4] = a2; }
    // a whole buffer in place; rev = from the end to the start (forwards then backwards = zero phase)
    void run(float* x, size_t n, bool rev = false) {
        if (rev) for (size_t i = n; i-- > 0;) x[i] = (float)run(x[i]);
        else for (size_t i = 0; i < n; i++) x[i] = (float)run(x[i]);
    }

    static Biquad lowpass(double f, double q, double sr) { const W w(f, q, sr); return make((1 - w.c) / 2, 1 - w.c, (1 - w.c) / 2, 1 + w.al, -2 * w.c, 1 - w.al); }
    static Biquad highpass(double f, double q, double sr) { const W w(f, q, sr); return make((1 + w.c) / 2, -(1 + w.c), (1 + w.c) / 2, 1 + w.al, -2 * w.c, 1 - w.al); }
    static Biquad bandpass(double f, double q, double sr) { const W w(f, q, sr); return make(w.al, 0, -w.al, 1 + w.al, -2 * w.c, 1 - w.al); }   // 0 dB at the centre
    static Biquad allpass(double f, double q, double sr) { const W w(f, q, sr); return make(1 - w.al, -2 * w.c, 1 + w.al, 1 + w.al, -2 * w.c, 1 - w.al); }
    static Biquad bell(double f, double q, double db, double sr) {
        const W w(f, q, sr); const double A = smath::pow(10.0, db / 40);
        return make(1 + w.al * A, -2 * w.c, 1 - w.al * A, 1 + w.al / A, -2 * w.c, 1 - w.al / A);
    }
    // the bell as it is on paper, up to the highs at any rate, where the cookbook's gets too narrow above rate / 8 (fitted at 0, f
    // and by its slope there, after M. Vicanek, "Matched Second Order Digital Filters", 2016)
    static Biquad trueBell(double f, double q, double db, double sr) {
        f = std::min(f, sr * 0.49); const double A = smath::pow(10.0, db / 40), G2 = smath::pow(10.0, db / 10), w = kTau * f / sr, d = 1 / (2 * A * q), e = smath::exp(-d * w), a2 = e * e;
        const double a1 = -2 * e * (d <= 1 ? smath::cos(std::sqrt(1 - d * d) * w) : smath::cosh(std::sqrt(d * d - 1) * w)), p1 = smath::pow(smath::sin(w / 2), 2), p0 = 1 - p1, p2 = 4 * p0 * p1;
        const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
        const double R1 = (A0 * p0 + A1 * p1 + A2 * p2) * G2, R2 = (-A0 + A1 + 4 * (p0 - p1) * A2) * G2, B0 = A0, B2 = (R1 - R2 * p1 - B0) / (4 * p1 * p1), B1 = std::max(0.0, R2 + B0 + 4 * (p1 - p0) * B2);
        const double s0 = std::sqrt(B0), s1 = std::sqrt(B1), W = 0.5 * (s0 + s1), b0 = 0.5 * (W + std::sqrt(std::max(0.0, W * W + B2)));
        return make(b0, 0.5 * (s0 - s1), -B2 / (4 * b0), 1, a1, a2);
    }
    static Biquad lowShelf(double f, double q, double db, double sr) {
        const W w(f, q, sr); const double A = smath::pow(10.0, db / 40), s = 2 * std::sqrt(A) * w.al, p = A + 1, m = A - 1;
        return make(A * (p - m * w.c + s), 2 * A * (m - p * w.c), A * (p - m * w.c - s), p + m * w.c + s, -2 * (m + p * w.c), p + m * w.c - s);
    }
    static Biquad highShelf(double f, double q, double db, double sr) {
        const W w(f, q, sr); const double A = smath::pow(10.0, db / 40), s = 2 * std::sqrt(A) * w.al, p = A + 1, m = A - 1;
        return make(A * (p + m * w.c + s), -2 * A * (m + p * w.c), A * (p + m * w.c - s), p - m * w.c + s, 2 * (m - p * w.c), p - m * w.c - s);
    }

private:
    struct W { double c, al; W(double f, double q, double sr) { const double w = kTau * f / sr; c = smath::cos(w); al = smath::sin(w) / (2 * q); } };
    static Biquad make(double B0, double B1, double B2, double A0, double A1, double A2) { Biquad b; b.b0 = B0 / A0; b.b1 = B1 / A0; b.b2 = B2 / A0; b.a1 = A1 / A0; b.a2 = A2 / A0; return b; }
};

}  // namespace dsp
}  // namespace al
