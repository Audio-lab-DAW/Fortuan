// SPDX-License-Identifier: GPL-3.0-or-later
// al_noiseshape.h: measures the noise of every mode at 44.1, 48, 96 and 192 kHz, 16 bit (FFT), and checks the TPDF
// level, what Gentle and Strong gain over TPDF, stability with full scale and clipping input, and determinism.
//   clang++ -std=c++17 -O2 native/tests/noiseshape_test.cpp -o noiseshape_test && ./noiseshape_test
#include "../dsp/al_fft.h"
#include "../dsp/al_noiseshape.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace al::dsp;

static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) {
    total++;
    if (!ok) fails++;
    printf("%s %-64s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v);
}

// what the shaped modes must gain over TPDF in ear weighted noise (dB), and the most total noise they may add
static constexpr double kGentleGain = 9, kStrongGain = 15, kGentleRise = 8.5, kStrongRise = 18.5;
// The same under ITU-R 468, a noise weighting the design does not use. It counts 6 to 16 kHz far more than the
// threshold of hearing does, so the gain is small at 44.1 and 48 kHz: only a floor is checked.
static constexpr double kGentle468 = 3, kStrong468 = 3;

static const char* modeName(DitherMode m) {
    return m == DitherMode::Off ? "Off" : m == DitherMode::Tpdf ? "Tpdf" : m == DitherMode::Gentle ? "Gentle" : "Strong";
}

// ITU-R BS.468 noise weighting (the usual closed-form fit), as a power factor
static double itu468(double f) {
    const double f2 = f * f, f3 = f2 * f, f4 = f2 * f2, f5 = f4 * f, f6 = f3 * f3;
    const double h1 = -4.737338981378384e-24 * f6 + 2.043828333606125e-15 * f4 - 1.363894795463638e-7 * f2 + 1;
    const double h2 = 1.306612257412824e-19 * f5 - 2.118150887518656e-11 * f3 + 5.559488023498642e-4 * f;
    const double r = 1.246332637532143e-4 * f / std::sqrt(h1 * h1 + h2 * h2);
    return r * r * std::pow(10.0, 1.82);
}
// ear weighting: the inverse of the threshold of hearing (no ceiling), 1 at 1 kHz
static double earWeight(double f) { return std::pow(10.0, -0.1 * (hearingThresholdDb(f) - hearingThresholdDb(1000))); }

static double db(double power) { return 10 * std::log10(std::max(power, 1e-30)); }

struct Levels { double full = 0, band = 0, ear = 0, r468 = 0, low = 0, mid = 0, high = 0; };

// Welch spectrum (Hann, half overlap) of the noise, summed under each weighting; levels are dB re amplitude 1.0 rms
static Levels measure(const std::vector<double>& noise, double sr) {
    constexpr size_t N = 16384;
    RealFft<double> fft(N);
    std::vector<double> win(N), x(N), p(N / 2 + 1, 0.0);
    std::vector<std::complex<double>> X(N / 2 + 1);
    double wsum = 0;
    for (size_t i = 0; i < N; i++) { win[i] = 0.5 - 0.5 * std::cos(kTau * (double)i / N); wsum += win[i] * win[i]; }
    size_t frames = 0;
    for (size_t at = 0; at + N <= noise.size(); at += N / 2, frames++) {
        for (size_t i = 0; i < N; i++) x[i] = noise[at + i] * win[i];
        fft.forward(x.data(), X.data());
        for (size_t k = 0; k <= N / 2; k++) p[k] += std::norm(X[k]) * (k == 0 || k == N / 2 ? 1 : 2);
    }
    double full = 0, band = 0, ear = 0, r468 = 0, sec[3] = {}, cnt[3] = {};
    for (size_t k = 0; k <= N / 2; k++) {
        const double v = p[k] / ((double)frames * wsum * N), f = (double)k * sr / N;
        full += v;
        if (f >= 20 && f <= 20000) { band += v; ear += v * earWeight(f); r468 += v * itu468(f); }
        if (k > 0 && k < N / 2) { const int s = (int)(3 * k / (N / 2)); sec[s] += v; cnt[s] += 1; }
    }
    return {db(full), db(band), db(ear), db(r468), db(sec[0] / cnt[0]), db(sec[1] / cnt[1]), db(sec[2] / cnt[2])};
}

static std::vector<float> sine(size_t n, double hz, double sr, double amp) {
    std::vector<float> x(n);
    for (size_t i = 0; i < n; i++) x[i] = (float)(amp * std::sin(kTau * hz * (double)i / sr));
    return x;
}

static std::vector<int32_t> run(DitherMode m, int bits, double sr, const std::vector<float>& in, uint32_t seed = 1, int block = 512, int ch = 0) {
    NoiseShaper s;
    s.prepare(m, bits, sr, ch + 1, seed);
    std::vector<int32_t> out(in.size());
    for (size_t i = 0; i < in.size(); i += (size_t)block) s.process(ch, &in[i], &out[i], (int)std::min<size_t>((size_t)block, in.size() - i));
    return out;
}

static std::vector<double> noiseOf(const std::vector<float>& in, const std::vector<int32_t>& out, int bits, size_t from, size_t to) {
    const double lsb = 1.0 / (double)(1 << (bits - 1));
    std::vector<double> e(to - from);
    for (size_t i = from; i < to; i++) e[i - from] = out[i] * lsb - (double)in[i];
    return e;
}

static double rmsDb(const std::vector<double>& e) {
    double s = 0;
    for (double v : e) s += v * v;
    return db(s / (double)e.size());
}

static void spectra() {
    const double tpdfLevel = 20 * std::log10(0.5 / 32768.0);   // rounding 1/12 + dither 1/6 = 1/4 step squared
    printf("\n16 bit, 997 Hz sine at -20 dBFS; noise in dB re full scale (amplitude 1.0), rms\n");
    printf("%8s %-7s %10s %10s %12s %10s\n", "rate", "mode", "full band", "20-20k", "ear weighted", "ITU-468");
    struct Row { double sr; DitherMode m; Levels l; double gain; };
    std::vector<Row> rows;
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const auto in = sine((size_t)1 << 20, 997, sr, 0.1);
        for (auto m : {DitherMode::Off, DitherMode::Tpdf, DitherMode::Gentle, DitherMode::Strong}) {
            const auto out = run(m, 16, sr, in);
            const Levels l = measure(noiseOf(in, out, 16, 0, in.size()), sr);
            printf("%8.0f %-7s %10.2f %10.2f %12.2f %10.2f\n", sr, modeName(m), l.full, l.band, l.ear, l.r468);
            rows.push_back({sr, m, l, designShaper(m, sr).noiseGainDb});
        }
    }
    printf("\n");
    for (size_t i = 0; i < rows.size(); i += 4) {
        const std::string at = " at " + std::to_string((int)rows[i].sr);
        const Levels &t = rows[i + 1].l, &g = rows[i + 2].l, &s = rows[i + 3].l;
        check("tpdf_level_is_half_a_step_rms" + at, std::fabs(t.full - tpdfLevel) < 0.1, t.full);
        check("tpdf_is_flat (top third against bottom)" + at, std::fabs(t.high - t.low) < 0.3 && std::fabs(t.mid - t.low) < 0.3, t.high - t.low);
        check("gentle_ear_weighted_gain_over_tpdf_dB" + at, t.ear - g.ear >= kGentleGain, t.ear - g.ear);
        check("strong_ear_weighted_gain_over_tpdf_dB" + at, t.ear - s.ear >= kStrongGain, t.ear - s.ear);
        check("gentle_468_gain_over_tpdf_dB" + at, t.r468 - g.r468 >= kGentle468, t.r468 - g.r468);
        check("strong_468_gain_over_tpdf_dB" + at, t.r468 - s.r468 >= kStrong468, t.r468 - s.r468);
        check("strong_beats_gentle_ear_weighted" + at, g.ear - s.ear > 3, g.ear - s.ear);
        check("gentle_total_rise_dB" + at, g.full - t.full <= kGentleRise, g.full - t.full);
        check("strong_total_rise_dB" + at, s.full - t.full <= kStrongRise, s.full - t.full);
        for (size_t k = 2; k < 4; k++)
            check(std::string("rise_is_as_designed ") + modeName(rows[i + k].m) + at, std::fabs(rows[i + k].l.full - t.full - rows[i + k].gain) < 0.3, rows[i + k].l.full - t.full - rows[i + k].gain);
    }
}

// full scale, hard clipping and broken input: stays in range, follows the signal, and is back to normal at once
static void stability(DitherMode m, double sr, int bits) {
    const std::string at = std::string(" ") + modeName(m) + " " + std::to_string((int)sr) + " " + std::to_string(bits) + " bit";
    const int32_t top = (1 << (bits - 1)) - 1, bottom = -top - 1;
    const size_t n = 1 << 16;
    std::vector<float> in = sine(n, 997, sr, 1.0);                     // full scale
    const auto over = sine(n, 311, sr, 8.0);                           // heavily clipped
    in.insert(in.end(), over.begin(), over.end());
    in.insert(in.end(), 4096, 3.0f);                                   // stuck over the top
    const size_t stuckEnd = in.size();
    in.insert(in.end(), 4096, -3.0f);
    const float inf = std::numeric_limits<float>::infinity();
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), inf, -inf, 1e30f, -1e30f}) in.insert(in.end(), 64, bad);
    const size_t quietAt = in.size();
    const auto quiet = sine(n, 997, sr, 0.1);
    in.insert(in.end(), quiet.begin(), quiet.end());

    const auto out = run(m, bits, sr, in);
    bool inRange = true;
    for (int32_t v : out) inRange = inRange && v >= bottom && v <= top;
    check("output_stays_in_range" + at, inRange, inRange);
    bool held = true;
    for (size_t i = stuckEnd - 2048; i < stuckEnd; i++) held = held && out[i] == top;
    check("stuck_over_the_top_holds_the_top" + at, held, held);
    bool follows = true;   // while clipping hard the output has the input's sign (no oscillation)
    for (size_t i = n; i < 2 * n; i++)
        if (std::fabs(in[i]) > 2) follows = follows && (in[i] > 0 ? out[i] > top / 2 : out[i] < bottom / 2);
    check("clipping_does_not_oscillate" + at, follows, follows);

    const double normal = rmsDb(noiseOf(quiet, run(m, bits, sr, quiet), bits, 0, n));
    const double after = rmsDb(noiseOf(in, out, bits, quietAt + 64, quietAt + 64 + 4096));
    const double full = rmsDb(noiseOf(in, out, bits, 256, n / 2));
    check("noise_is_normal_right_after_the_abuse_dB" + at, std::fabs(after - normal) < 1.5, after - normal);
    // at full scale the dither may clip the peaks a little; the noise must stay in the same place
    check("noise_at_full_scale_dB_over_normal" + at, full - normal < 2, full - normal);
}

static void basics() {
    const auto in = sine(20000, 997, 48000, 0.3);
    for (auto m : {DitherMode::Off, DitherMode::Tpdf, DitherMode::Gentle, DitherMode::Strong}) {
        const std::string at = std::string(" ") + modeName(m);
        const auto a = run(m, 16, 48000, in, 7, 512), b = run(m, 16, 48000, in, 7, 1), c = run(m, 16, 48000, in, 7, 4801);
        check("same_seed_same_output_in_any_block_size" + at, a == b && a == c, a == b && a == c);
        NoiseShaper s;
        s.prepare(m, 16, 48000, 2, 7);
        std::vector<int32_t> first(in.size()), again(in.size()), other(in.size());
        s.process(0, in.data(), first.data(), (int)in.size());
        s.process(1, in.data(), other.data(), (int)in.size());
        s.reset();
        s.process(0, in.data(), again.data(), (int)in.size());
        check("reset_repeats_the_output" + at, first == a && again == a, first == a && again == a);
        if (m != DitherMode::Off) {
            check("channels_get_different_dither" + at, first != other, first != other);
            check("another_seed_gives_other_dither" + at, a != run(m, 16, 48000, in, 8), 1);
        }
    }
    const auto off = run(DitherMode::Off, 16, 48000, in);
    bool exact = true;
    for (size_t i = 0; i < in.size(); i++) exact = exact && off[i] == (int32_t)std::floor((double)in[i] * 32768 + 0.5);
    check("off_is_plain_rounding", exact, exact);
    for (int bits : {8, 24}) {
        const auto x = sine((size_t)1 << 17, 997, 48000, 0.1);
        const double got = rmsDb(noiseOf(x, run(DitherMode::Tpdf, bits, 48000, x), bits, 0, x.size()));
        const double want = 20 * std::log10(0.5 / (double)(1 << (bits - 1)));
        check("tpdf_level_at_" + std::to_string(bits) + "_bit_dB_off_half_a_step", std::fabs(got - want) < 0.15, got - want);
    }
    for (double sr : {8000.0, 22050.0, 88200.0, 176400.0, 352800.0, 384000.0, 705600.0, 768000.0})
        for (auto m : {DitherMode::Gentle, DitherMode::Strong}) {
            const ShaperFilter f = designShaper(m, sr);
            const auto x = sine((size_t)1 << 17, 997, sr, 0.1);
            const double rise = rmsDb(noiseOf(x, run(m, 16, sr, x), 16, 0, x.size())) - 20 * std::log10(0.5 / 32768.0);
            const bool ok = f.order > 0 && std::isfinite(rise) && std::fabs(rise - f.noiseGainDb) < 0.5 && rise <= (m == DitherMode::Gentle ? kGentleRise : kStrongRise);
            check(std::string("rate_works, total rise in dB ") + modeName(m) + " " + std::to_string((int)sr), ok, rise);
        }
}

int main() {
    spectra();
    for (auto m : {DitherMode::Off, DitherMode::Tpdf, DitherMode::Gentle, DitherMode::Strong})
        for (double sr : {44100.0, 192000.0, 768000.0}) stability(m, sr, 16);
    for (auto m : {DitherMode::Gentle, DitherMode::Strong}) { stability(m, 48000, 8); stability(m, 48000, 24); }
    basics();
    printf("\n%d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
