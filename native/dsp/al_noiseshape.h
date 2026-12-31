// SPDX-License-Identifier: GPL-3.0-or-later
// Dither and noise shaping: float to 8..24 bit integers.
//   Off     plain rounding
//   Tpdf    triangular dither of +-1 step, flat noise
//   Gentle  noise moved away from where the ear is sensitive, small rise of the total noise
//   Strong  a deep dip around 2 to 5 kHz, paid for with more noise near and above the top of hearing
// The shaping filters are computed here for the sample rate in use (no copied coefficient tables):
// the threshold of hearing in quiet (Terhardt's formula, with a ceiling) is turned upside down into a weighting,
// and linear prediction (autocorrelation, Levinson-Durbin) gives the minimum phase FIR with a leading 1 that
// leaves the least weighted noise. That filter is fed with the past errors.
// NoiseShaper::prepare() designs and allocates (not for the audio thread); process() does neither.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "al_dsp_base.h"

namespace al {
namespace dsp {

enum class DitherMode { Off, Tpdf, Gentle, Strong };

// The shaping filter 1 + c[0] z^-1 + ... + c[order - 1] z^-order. order 0 = flat.
struct ShaperFilter {
    static constexpr int kMaxOrder = 32;
    int order = 0;
    double c[kMaxOrder] = {};
    double noiseGainDb = 0;   // how much the total (unweighted, full band) noise grows
};

// Threshold of hearing in quiet, in dB SPL (Terhardt 1979).
inline double hearingThresholdDb(double hz) {
    const double k = (hz < 20 ? 20 : hz) / 1000.0, d = k - 3.3;
    return 3.64 * std::pow(k, -0.8) - 6.5 * std::exp(-0.6 * d * d) + 0.001 * k * k * k * k;
}

namespace noiseshape_detail {

constexpr int kGrid = 8192;

// Levinson-Durbin on r[0..order]: writes the predictor error filter's a[1..order] into c.
inline void levinson(const double* r, int order, double* c) {
    double a[ShaperFilter::kMaxOrder + 1] = {1}, prev[ShaperFilter::kMaxOrder + 1] = {1};
    double err = r[0];
    for (int i = 1; i <= order; i++) {
        double acc = r[i];
        for (int j = 1; j < i; j++) acc += a[j] * r[i - j];
        double k = err > 0 ? -acc / err : 0;
        k = clampd(k, -0.999999, 0.999999);   // inside the unit circle: stays minimum phase
        for (int j = 0; j <= i; j++) prev[j] = a[j];
        for (int j = 1; j < i; j++) a[j] = prev[j] + k * prev[i - j];
        a[i] = k;
        err *= 1 - k * k;
    }
    for (int j = 0; j < order; j++) c[j] = a[j + 1];
}

}  // namespace noiseshape_detail

inline ShaperFilter designShaper(DitherMode mode, double sampleRate) {
    ShaperFilter f;
    if (mode != DitherMode::Gentle && mode != DitherMode::Strong) return f;
    if (!(sampleRate >= 8000) || !finite(sampleRate)) return f;
    const bool strong = mode == DitherMode::Strong;
    const int order = strong ? 16 : 9;
    const double ceilingDb = strong ? 40 : 25;   // how far the threshold may rise above its lowest point
    const double maxGainDb = strong ? 18 : 8;    // the most total noise may grow
    const double load = strong ? 1e-6 : 1e-4;    // white loading of r[0], tames the coefficients
    constexpr int n = noiseshape_detail::kGrid;

    // the threshold above its minimum (about -5 dB at 3.3 kHz), limited
    std::vector<double> t((size_t)n);
    const double floorDb = hearingThresholdDb(3300);
    for (int i = 0; i < n; i++) {
        const double hz = (i + 0.5) * 0.5 * sampleRate / n;
        t[(size_t)i] = clampd(hearingThresholdDb(hz) - floorDb, 0, ceilingDb);
    }
    // cos(k * w) for every grid point and lag, by the Chebyshev recurrence
    std::vector<double> cs((size_t)n * (size_t)(order + 1));
    for (int i = 0; i < n; i++) {
        const double c1 = std::cos(kPi * (i + 0.5) / n);
        double c0 = 1, c = c1;
        cs[(size_t)i * (size_t)(order + 1)] = 1;
        for (int k = 1; k <= order; k++) {
            cs[(size_t)i * (size_t)(order + 1) + (size_t)k] = c;
            const double next = 2 * c1 * c - c0;
            c0 = c;
            c = next;
        }
    }
    // the strength of the weighting (1 = the whole inverse threshold), as large as the noise limit allows
    auto solve = [&](double strength, double* c) {
        double r[ShaperFilter::kMaxOrder + 1] = {};
        for (int i = 0; i < n; i++) {
            const double w = std::pow(10.0, -0.1 * strength * t[(size_t)i]);
            for (int k = 0; k <= order; k++) r[k] += w * cs[(size_t)i * (size_t)(order + 1) + (size_t)k];
        }
        r[0] *= 1 + load;
        noiseshape_detail::levinson(r, order, c);
        double g = 1;
        for (int k = 0; k < order; k++) g += c[k] * c[k];
        return 10 * std::log10(g);
    };
    double lo = 0, hi = 1;
    double gain = solve(hi, f.c);
    if (gain > maxGainDb) {
        for (int it = 0; it < 24; it++) {
            const double mid = 0.5 * (lo + hi);
            if (solve(mid, f.c) > maxGainDb) hi = mid; else lo = mid;
        }
        gain = solve(lo, f.c);
    }
    f.order = order;
    f.noiseGainDb = gain;
    return f;
}

// prepare() once, then process() block by block, each channel on its own. The same seed, settings and input
// give the same output, however the input is cut into blocks.
class NoiseShaper {
public:
    void prepare(DitherMode mode, int bits, double sampleRate, int channels, uint32_t seed = 1) {
        mode_ = mode;
        bits_ = bits < 8 ? 8 : (bits > 24 ? 24 : bits);
        seed_ = seed;
        filter_ = designShaper(mode, sampleRate);
        ch_.assign((size_t)(channels > 0 ? channels : 1), Channel{});
        reset();
    }
    // forget the past errors and start the dither over
    void reset() {
        for (size_t i = 0; i < ch_.size(); i++) {
            ch_[i] = Channel{};
            // spread the seeds, so that channels and neighbouring seeds get unrelated dither
            uint32_t s = seed_ + 0x9E3779B9u * (uint32_t)(i + 1);
            s ^= s >> 16; s *= 0x85EBCA6Bu; s ^= s >> 13; s *= 0xC2B2AE35u; s ^= s >> 16;
            ch_[i].noise.seed(s);
        }
    }
    void process(int channel, const float* in, int32_t* out, int n) {
        if (channel < 0 || (size_t)channel >= ch_.size()) return;
        Channel& ch = ch_[(size_t)channel];
        const double scale = (double)((int64_t)1 << (bits_ - 1)), top = scale - 1, bottom = -scale;
        const bool dither = mode_ != DitherMode::Off;
        const int order = filter_.order;
        for (int i = 0; i < n; i++) {
            double x = (double)in[i] * scale;
            x = std::isnan(x) ? 0.0 : clampd(x, 2 * bottom, 2 * scale);
            const double* past = ch.err + ch.pos;   // past[0] is the newest error
            double v = x;
            for (int k = 0; k < order; k++) v += filter_.c[k] * past[k];
            double d = 0;
            if (dither) {
                const double a = ch.noise.next();
                const double b = ch.noise.next();
                d = 0.5 * (a - b);
            }
            const double y = clampd(std::floor(v + d + 0.5), bottom, top);
            out[i] = (int32_t)y;
            if (order) {
                // Unclipped the error is within +-1.5 steps. Clipping would make it huge and set the loop ringing.
                const double e = clampd(y - v, -1.5, 1.5);
                ch.pos = ch.pos ? ch.pos - 1 : kLen - 1;
                ch.err[ch.pos] = ch.err[ch.pos + kLen] = e;
            }
        }
    }
    const ShaperFilter& filter() const { return filter_; }
    DitherMode mode() const { return mode_; }
    int bits() const { return bits_; }
    int channels() const { return (int)ch_.size(); }

private:
    static constexpr int kLen = ShaperFilter::kMaxOrder;
    struct Channel {
        double err[2 * kLen] = {};   // every error twice, so the newest `order` are always in one run
        int pos = 0;
        Noise noise;
    };
    DitherMode mode_ = DitherMode::Off;
    int bits_ = 16;
    uint32_t seed_ = 1;
    ShaperFilter filter_;
    std::vector<Channel> ch_;
};

}  // namespace dsp
}  // namespace al
