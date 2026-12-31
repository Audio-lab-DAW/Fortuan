// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// al_fade.h: the shape of a clip's fade. `fis` / `fos` of a clip (the scene's "si" / "so"): true = S (raised cosine), or
// [skew, slope] = Ableton Live's fade, as measured from its exports: a cubic S, `skew` moves its middle, `slope` bends it;
// [curve, shape, 1] = REAPER's fade, measured from its renders: shape 0 straight, 1 fast, 5 S, 6 sharp S, bent by curve.
#pragma once
#include <algorithm>
#include <cmath>
namespace al {
struct FadeS {
    enum Kind : unsigned char { Straight, S, Cubic, Reaper } kind = Straight;
    float skew = 0, slope = 0;   // -1 .. 1; Reaper: its curve, its shape
    FadeS() = default;
    FadeS(bool s) : kind(s ? S : Straight) {}
    FadeS(double k, double l) : kind(Cubic), skew((float)std::max(-1.0, std::min(1.0, k))), slope((float)std::max(-1.0, std::min(1.0, l))) {}
    static FadeS reaper(int shape, double curve) {   // 2, 3 and 4 are the straight one with a curve
        FadeS f(curve, 0.0);
        f.kind = shape == 0 && curve == 0 ? Straight : Reaper;
        f.slope = shape == 1 || shape == 5 || shape == 6 ? (float)shape : 0.f;
        return f;
    }
    static FadeS of(const double* v, size_t n) { return n >= 3 ? reaper((int)v[1], v[0]) : n == 2 ? FadeS(v[0], v[1]) : FadeS(); }   // the numbers in the song
    explicit operator bool() const { return kind != Straight; }
    bool operator==(const FadeS& o) const { return kind == o.kind && skew == o.skew && slope == o.slope; }
    bool operator!=(const FadeS& o) const { return !(*this == o); }
    float at(float x) const {   // x 0 (silent) .. 1
        if (kind == Straight) return x;
        if (kind == S) return 0.5f - 0.5f * std::cos(3.14159265358979f * x);
        if (kind == Reaper) return bend(x, skew);
        const float s = std::fabs(skew), r = 1 - s, t = skew < 0 ? 1 - x : x;
        const float u = s == 0 ? t : t * (r * r + t * (s * r * (2 - s) + t * (2 * s * s * r + t * s * s * s)));
        float y = u * u * (3 - 2 * u);
        if (skew < 0) y = 1 - y;
        return y + slope * y * (1 - y);
    }
private:
    float bend(float x, float c) const {
        if (slope == 5 && c < 0) return 1 - bend(1 - x, -c);
        const float q = 1 - x, x4 = x * x * x * x, q4 = q * q * q * q;
        const float f = slope == 1 ? 1 - q * q : slope == 5 ? x * x * (3 - 2 * x) : slope == 6 ? (x < 0.5f ? 8 * x4 : 1 - 8 * q4) : x;
        if (c == 0 || slope == 6) return f;
        if (slope == 5) {   // the same S, its place moved: a hyperbola, and what is left of it as a polynomial
            const float k = (1 + c / 2) / (1 - c / 2);
            const float more = (((((((-11.3789f * x + 34.6204f) * x - 42.8307f) * x + 27.3006f) * x - 9.4224f) * x + 1.7872f) * x - 0.0747f) * x + 0.0044f);
            const float u = std::min(1.f, x / (k - (k - 1) * x) + x * q * more * std::pow(c, 2.3f + 1.5f * x));
            return u * u * (3 - 2 * u);
        }
        const float to = c > 0 ? x4 : slope == 1 ? std::sqrt(1 - q4 * q4) : 1 - q4;
        return f + std::fabs(c) * (to - f);
    }
};
}  // namespace al
