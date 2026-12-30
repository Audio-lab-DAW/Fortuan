// al_fade.h: the shape of a clip's fade. `fis` / `fos` of a clip (the scene's "si" / "so"): true = S (raised cosine), or
// [skew, slope] = Ableton Live's fade, as measured from its exports: a cubic S, `skew` moves its middle, `slope` bends it.
#pragma once
#include <algorithm>
#include <cmath>
namespace al {
struct FadeS {
    enum Kind : unsigned char { Straight, S, Cubic } kind = Straight;
    float skew = 0, slope = 0;   // -1 .. 1, Cubic only
    FadeS() = default;
    FadeS(bool s) : kind(s ? S : Straight) {}
    FadeS(double k, double l) : kind(Cubic), skew((float)std::max(-1.0, std::min(1.0, k))), slope((float)std::max(-1.0, std::min(1.0, l))) {}
    explicit operator bool() const { return kind != Straight; }
    bool operator==(const FadeS& o) const { return kind == o.kind && skew == o.skew && slope == o.slope; }
    bool operator!=(const FadeS& o) const { return !(*this == o); }
    float at(float x) const {   // x 0 (silent) .. 1
        if (kind == Straight) return x;
        if (kind == S) return 0.5f - 0.5f * std::cos(3.14159265358979f * x);
        const float s = std::fabs(skew), r = 1 - s, t = skew < 0 ? 1 - x : x;
        const float u = s == 0 ? t : t * (r * r + t * (s * r * (2 - s) + t * (2 * s * s * r + t * s * s * s)));
        float y = u * u * (3 - 2 * u);
        if (skew < 0) y = 1 - y;
        return y + slope * y * (1 - y);
    }
};
}  // namespace al
