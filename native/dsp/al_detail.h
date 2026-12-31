// SPDX-License-Identifier: GPL-3.0-or-later
// Detail: the clarity and sharpening sliders of a photo editor, for a finished sound file. Offline, whole buffers, mono or
// stereo, 44.1 to 384 kHz. Every control: 0 = off, up to 1 = the musical range, up to 3 = pushed hard, for sound design.
//   clarity   more contrast inside the spectrum: tones stand out, the haze between them sinks (an unsharp mask of the log
//             spectrum), most between 1 and 8 kHz, each region's energy kept
//   sharpen   sharper attacks: four bands, each lifted only while its level rises
//   air       new treble above the file's real upper limit (an MP3 cut at 16 kHz, a 44.1 kHz file now at 176.4): the band
//             under the limit is copied upwards and follows its slope and its movement
//   texture   quiet inner detail comes up, band by band; loud moments and a steady noise floor stay where they are
//   warmth    soft even harmonics of the low and middle range
//   crunch    new second and third harmonics of 1.5 to 12 kHz, as strong at any level as their source: grain that was not there
// Use:
//   DetailSettings s = kDetailPresets[0].set;  DetailReport r;
//   processDetail(in, out, 2, frames, rate, s, &r, [&](float p) { return !stopped; });   out may be in; false = stopped, out untouched
//   then turn the result down by r.headroomGainDb(-1) where the format cannot go over full scale. Nothing is limited here.
// A part of a sound, exactly as the whole render has it (live preview: a few seconds take a few hundredths of a second):
//   DetailPlan plan;  planDetail(in, 2, frames, rate, plan);            // once per sound: it does not depend on the sliders
//   double trim = 0;  processDetailWindow(in, part, start, count, plan, s, trim);   // the loudness gain is the caller's: DetailReport::trimDb
// How: each stage adds only a difference to the input, so what a control leaves alone passes unchanged, nothing moves in
// time and the length stays. Moving gains are worked out from both channels together, so the image keeps still. After clarity,
// sharpen, texture and warmth one fixed gain brings the loudness (LUFS) back; air comes after it. All at 0: out is in, bit
// for bit. No random numbers: the same input gives the same output.
// It allocates (about one copy of the audio) and takes seconds: a job for a worker thread, never the audio thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <functional>
#include <vector>
#include "al_dsp_base.h"
#include "al_fft.h"
#include "al_oversample.h"
#include "al_loudness.h"

namespace al {
namespace dsp {

struct DetailSettings {
    double clarity = 0, sharpen = 0, air = 0, texture = 0, warmth = 0;   // 0..3
    bool matchLoudness = true;
    double crunch = 0;                                                  // 0..3 (last, so the presets keep their order)
};

struct DetailPreset { const char* name; const char* about; DetailSettings set; };
inline constexpr int kDetailPresetCount = 7;
inline const DetailPreset kDetailPresets[kDetailPresetCount] = {
    {"Subtle polish", "A little of everything: clearer and livelier, hard to point at.", {0.35, 0.3, 0.4, 0.3, 0.2, true}},
    {"Restore MP3 highs", "Builds new treble above the point where an MP3 was cut off.", {0, 0.15, 1, 0, 0, true}},
    {"Crisp", "Sharper attacks and clear tones, for drums and dense mixes.", {0.7, 0.9, 0.6, 0.2, 0, true}},
    {"Inner detail", "Brings up tails, breaths and rooms, with a warm middle.", {0.25, 0, 0.4, 1, 0.6, true}},
    {"Glass skeleton", "Wild: only the strongest tones stay, thin and glassy.", {3, 1, 2, 0.5, 0, true}},
    {"Overgrown", "Wild: attacks snap, tails swell up and the harmonics grow.", {1.2, 3, 2.5, 3, 3, true}},
    {"Extra crunch", "New grain on top of the notes: sharp, dense and bright.", {0.5, 0.6, 0.6, 0.4, 0.1, true, 2}},
};

struct DetailReport {
    double lufsIn = kNoLoudness, lufsOut = kNoLoudness;   // integrated
    double truePeakInDb = -240, truePeakOutDb = -240;     // dBTP; above 0 the result clips in a whole-number format
    double trimDb = 0;                                    // the gain that brought the loudness back
    double topHz = 0;                                     // the upper limit found (only looked for when air is on)
    bool airAdded = false;                                // false with air on: no room above the limit (upsample first) or no treble to build from
    double headroomGainDb(double ceilingDb = -1) const { return std::min(0.0, ceilingDb - truePeakOutDb); }
};

// What the stages must know about the whole sound. From the untouched sound, so one plan serves every setting of the sliders
struct DetailPlan {
    double rate = 0; size_t frames = 0; int channels = 0;
    double dc[2] = {0, 0};
    std::vector<std::vector<float>> levels;               // texture: how often each band has which level
    std::vector<double> mean; long looks = 0;             // air: the mean spectrum
    bool ok() const { return channels > 0 && frames > 0; }
};

using DetailProgress = std::function<bool(float)>;        // 0..1 done; return false to stop

namespace detail_impl {

using Work = std::vector<std::vector<float>>;
using Step = std::function<bool(double)>;                 // the part done of this stage
constexpr double kLog2Db = 3.010299956639812;             // log2 of a power, in dB

inline double ctl(double v) { return finite(v) ? clampd(v, 0, 3) : 0; }
// one at 1, three at 3, straight in between
inline double push(double a, double one, double three) { return a <= 1 ? a * one : one + (a - 1) * 0.5 * (three - one); }
inline double sstep(double a, double b, double x) { const double t = clampd((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
inline size_t fftSize(double sr) { size_t n = 2048; while (sr > 66000 && n < 16384) { n *= 2; sr *= 0.5; } return n; }   // about 45 ms

// ---- zero-phase low pass that never rings (its impulse response is all positive), in runs over a long buffer ----
struct SoftLp {
    double c = 0, s1 = 0, s2 = 0;
    void set(double hz, double sr) { c = tauCoef(0.6436 / (kTau * hz), sr); }   // -3 dB at hz
    // out[0..n): x low passed; m further samples are looked at and not finished
    void run(const double* x, double* out, size_t n, size_t m) {
        const double g = 1 - c; double a = s1, b = s2;
        for (size_t i = 0; i < n + m; i++) {
            if (i == n) { s1 = flush(a); s2 = flush(b); }
            a = x[i] + c * (a - x[i]); b = a + c * (b - a); out[i] = b;
        }
        if (!m) { s1 = flush(a); s2 = flush(b); }
        a = b = 0;
        for (size_t i = n + m; i-- > 0;) { a = g * out[i] + c * a; b = g * a + c * b; out[i] = b; }
    }
};

// peak follower: up at once, down with a time constant
struct Hold {
    double e = 0, c = 0;
    void set(double sec, double sr) { c = tauCoef(sec, sr); }
    double tick(double v) { e = v > e ? v : flush(e * c); return e; }
};

// ---- crunch: new harmonics of the middle and high range ----
// Each band is divided by its own peak level, so the harmonics are as strong in a quiet passage as in a loud one, shaped by
// the second and third Chebyshev curves (a full-scale sine gives exactly its octave and twelfth), and only what lies above
// the band is kept. Worked at up to 4 times the rate so that nothing folds back.
inline bool crunchStage(Work& w, size_t n, double sr, double amount, const Step& step) {
    constexpr int B = 3;
    static constexpr double edge[B + 1] = {1500, 3000, 6000, 12000};
    const int C = (int)w.size(), os = sr < 60000 ? 4 : sr < 120000 ? 2 : 1;
    const double fs = sr * os, g2 = push(amount, .3, .9), g3 = push(amount, .2, .8);
    // late: frames a round trip through the halfband filters delays the sound; PAD: run-in on both sides of a block
    const size_t late = os == 1 ? 0 : os == 2 ? 31 : 47, RUN = 32768, PAD = std::max<size_t>(4096, (size_t)(.086 * sr));   // 20 times what the level remembers: a block, or a window, is as the whole
    for (int c = 0; c < C; c++) {
        const std::vector<float> src = w[(size_t)c];
        for (size_t p = 0; p < n; p += RUN) {
            const size_t len = std::min(RUN, n - p), a = p > PAD ? p - PAD : 0, b = std::min(n, p + len + PAD), m = b - a, mm = m + 64;
            std::vector<double> x(mm * (size_t)os, 0.0);
            Up2x u1, u2;
            for (size_t i = 0; i < mm; i++) {
                const double v = i < m ? src[a + i] : 0.0;
                if (os == 1) x[i] = v;
                else if (os == 2) u1.process(v, x[2 * i], x[2 * i + 1]);
                else { double h0, h1; u1.process(v, h0, h1); u2.process(h0, x[4 * i], x[4 * i + 1]); u2.process(h1, x[4 * i + 2], x[4 * i + 3]); }
            }
            const size_t N = x.size();
            std::vector<double> low[B + 1], h(N), under(N), sum(N, 0.0);
            for (int j = 0; j <= B; j++) { low[j].resize(N); SoftLp lp; lp.set(edge[j], fs); lp.run(x.data(), low[j].data(), N, 0); }
            for (int j = 0; j < B; j++) {
                Hold env; env.set(.004, fs);
                for (size_t i = 0; i < N; i++) {
                    const double v = low[j + 1][i] - low[j][i], e = env.tick(std::fabs(v));
                    if (e < 1e-7) { h[i] = 0; continue; }
                    const double u = v / e;
                    h[i] = e * (g2 * (2 * u * u - 1) + g3 * (4 * u * u * u - 3 * u));
                }
                SoftLp hp; hp.set(edge[j + 1], fs); hp.run(h.data(), under.data(), N, 0);
                for (size_t i = 0; i < N; i++) sum[i] += h[i] - under[i];
            }
            Down2x d1, d2;
            for (size_t i = 0; i < mm; i++) {
                double y;
                if (os == 1) y = sum[i];
                else if (os == 2) y = d1.process(sum[2 * i], sum[2 * i + 1]);
                else { const double h0 = d2.process(sum[4 * i], sum[4 * i + 1]), h1 = d2.process(sum[4 * i + 2], sum[4 * i + 3]); y = d1.process(h0, h1); }
                if (i < late) continue;
                const size_t at = a + i - late;
                if (at >= p && at < p + len) w[(size_t)c][at] = (float)(w[(size_t)c][at] + y);
            }
            if (!step(((double)c + (double)(p + len) / (double)n) / C)) return false;
        }
    }
    return true;
}

// ---- time domain: warmth, then sharpen ----
inline bool timeStage(Work& w, size_t n, double sr, double sharpen, double warmth, const Step& step) {
    const int C = (int)w.size(), CTL = std::max(1, (int)std::lround(sr / 12000));
    const size_t RUN = 32768, M = (size_t)std::ceil(sr * 0.06);
    constexpr int B = 4;
    static constexpr double cross[B - 1] = {220, 1100, 5000};
    static constexpr double hold[B] = {.060, .040, .030, .022}, fast[B] = {.0015, .0006, .0003, .0002}, slow[B] = {.030, .020, .014, .010}, much[B] = {.7, .9, 1, 1};
    SoftLp lp[2][B - 1], wl[2], wh[2];
    Hold env[B], heard, wEnv[2]; double sf[B] = {}, ss[B] = {}, g0[B], g1[B], cf[B], cs[B];
    DcBlock dc[2][2];
    for (int c = 0; c < C; c++) {
        for (int j = 0; j < B - 1; j++) lp[c][j].set(cross[j], sr);
        wl[c].set(2200, sr); wh[c].set(70, sr); dc[c][0].setCutoff(20, sr); dc[c][1].setCutoff(20, sr);
    }
    for (int j = 0; j < B; j++) { env[j].set(hold[j], sr); cf[j] = 1 - tauCoef(fast[j], sr); cs[j] = 1 - tauCoef(slow[j], sr); g0[j] = g1[j] = 0; }
    for (auto& e : wEnv) e.set(.06, sr);
    heard.set(.02, sr);
    const double top = push(sharpen, 5, 18), steep = push(sharpen, .45, 1.1), wAmt = push(warmth, .1, .5);
    std::vector<double> x[2], low[2][B - 1], a[2], b[2];
    for (int c = 0; c < C; c++) {
        x[c].resize(RUN + M);
        if (sharpen > 0) for (auto& v : low[c]) v.resize(RUN + M);
        if (warmth > 0) { a[c].resize(RUN + M); b[c].resize(RUN + M); }
    }
    double band[2][B] = {}; int ct = 0;
    // warmth changes what sharpen looks ahead at, so each has its own walk over the buffer
    for (int pass = 0; pass < 2; pass++) {
        if ((pass ? sharpen : warmth) <= 0) continue;
        for (size_t p = 0; p < n; p += RUN) {
            const size_t len = std::min(RUN, n - p), have = std::min(len + M, n - p);
            for (int c = 0; c < C; c++) {
                for (size_t i = 0; i < have; i++) x[c][i] = w[(size_t)c][p + i];
                std::fill(x[c].begin() + (long)have, x[c].begin() + (long)(len + M), 0.0);
            }
            if (!pass) {
                for (int c = 0; c < C; c++) { wl[c].run(x[c].data(), a[c].data(), len, M); wh[c].run(x[c].data(), b[c].data(), len, M); }
                for (size_t i = 0; i < len; i++) {
                    // the square of the band over its level: the second harmonic, as strong at any volume and in its place; the half takes its DC away
                    for (int c = 0; c < C; c++) {
                        const double v = a[c][i] - b[c][i], e = wEnv[c].tick(std::fabs(v)), h = dc[c][1].tick(dc[c][0].tick(e < 1e-9 ? 0 : v * v / e - 0.5 * e));
                        if (e >= 1e-9) w[(size_t)c][p + i] = (float)(x[c][i] + wAmt * h);
                    }
                }
            } else {
                for (int c = 0; c < C; c++) for (int j = 0; j < B - 1; j++) lp[c][j].run(x[c].data(), low[c][j].data(), len, M);
                for (size_t i = 0; i < len; i++) {
                    for (int c = 0; c < C; c++) {
                        double under = 0;
                        for (int j = 0; j < B - 1; j++) { band[c][j] = low[c][j][i] - under; under = low[c][j][i]; }
                        band[c][B - 1] = x[c][i] - under;
                    }
                    // the bands reach a little ahead of the sound; an attack counts only once the sound itself is there
                    const double here = 1.5 * heard.tick(C > 1 ? std::max(std::fabs(x[0][i]), std::fabs(x[1][i])) : std::fabs(x[0][i]));
                    for (int j = 0; j < B; j++) {
                        double m = std::fabs(band[0][j]); if (C > 1) m = std::max(m, std::fabs(band[1][j]));
                        const double e = env[j].tick(std::min(m, here)); sf[j] += cf[j] * (e - sf[j]); ss[j] += cs[j] * (e - ss[j]);
                    }
                    if (++ct >= CTL) {
                        ct = 0;
                        for (int j = 0; j < B; j++) {
                            g0[j] = g1[j];
                            const double rise = 10 * std::log10((sf[j] * sf[j] + 1e-10) / (ss[j] * ss[j] + 1e-10)) - 1.5;   // 1.5 dB: ripple, not an attack
                            g1[j] = rise > 0 ? dbToGain(top * much[j] * (1 - std::exp(-steep * rise / top))) - 1 : 0;
                            if (g1[j] < 1e-5) g1[j] = 0;
                        }
                    }
                    const double f = (double)(ct + 1) / CTL;
                    double g[B]; bool any = false;
                    for (int j = 0; j < B; j++) { g[j] = g0[j] + (g1[j] - g0[j]) * f; any |= g[j] != 0; }
                    if (any) for (int c = 0; c < C; c++) {
                        double y = x[c][i]; for (int j = 0; j < B; j++) y += g[j] * band[c][j];
                        w[(size_t)c][p + i] = (float)y;
                    }
                }
            }
            const double done = (double)(p + len) / (double)n;
            if (!step(warmth > 0 && sharpen > 0 ? 0.5 * (pass + done) : done)) return false;
        }
    }
    return true;
}

// ---- short-time spectrum: fn(X, D) writes the difference D wanted for the spectra X; the result is added in place ----
using Cf = std::complex<float>;
struct Frame { std::vector<Cf> X[2], D[2]; };
template <class Fn> inline bool spectralStage(Work& w, size_t n, size_t N, const Step& step, Fn&& fn) {
    const int C = (int)w.size(); const size_t H = N / 4, K = N / 2 + 1;
    RealFft<float> fft(N); Frame f; std::vector<float> win(N), t(N), ola[2];
    for (size_t i = 0; i < N; i++) win[i] = (float)std::sin(kPi * ((double)i + 0.5) / (double)N);   // twice: a Hann, which adds up to 2 at this hop
    for (int c = 0; c < C; c++) { f.X[c].assign(K, {}); f.D[c].assign(K, {}); ola[c].assign(N, 0.f); }
    const long frames = (long)((n + N - 1) / H) + 1;
    for (long m = 0; m < frames; m++) {
        const long at = (m + 1) * (long)H - (long)N, lo = std::max(0L, -at), hi = std::min((long)N, (long)n - at);
        bool sound = false;
        for (int c = 0; c < C && !sound; c++) for (long i = lo; i < hi; i++) if (w[(size_t)c][(size_t)(at + i)] != 0) { sound = true; break; }
        for (int c = 0; c < C; c++) {
            if (!sound) { std::fill(f.X[c].begin(), f.X[c].end(), Cf()); continue; }
            std::fill(t.begin(), t.end(), 0.f);
            for (long i = lo; i < hi; i++) t[(size_t)i] = w[(size_t)c][(size_t)(at + i)] * win[(size_t)i];
            fft.forward(t.data(), f.X[c].data());
        }
        const bool wrote = fn(f, sound);
        for (int c = 0; c < C; c++) {
            if (sound && wrote) {
                fft.inverse(f.D[c].data(), t.data());
                for (size_t i = 0; i < N; i++) ola[c][i] += t[i] * win[i] * 0.5f;
            }
            for (long i = std::max(0L, -at); i < (long)H && at + i < (long)n; i++) w[(size_t)c][(size_t)(at + i)] += ola[c][(size_t)i];
            std::memmove(ola[c].data(), ola[c].data() + H, (N - H) * sizeof(float));
            std::fill(ola[c].begin() + (long)(N - H), ola[c].end(), 0.f);
        }
        if (!(m & 63) && !step((double)m / (double)frames)) return false;
    }
    return true;
}

// a look over the whole file first: fn(power of every bin, both channels added, a full-scale sine reads 1), at most `most` frames
template <class Fn> inline bool survey(const Work& w, size_t n, size_t N, long most, const Step& step, Fn&& fn) {
    const int C = (int)w.size(); const size_t K = N / 2 + 1;
    RealFft<float> fft(N); std::vector<float> t(N), win(N); std::vector<Cf> X(K); std::vector<double> P(K);
    for (size_t i = 0; i < N; i++) win[i] = (float)((0.5 - 0.5 * std::cos(kTau * ((double)i + 0.5) / (double)N)) * 4 / (double)N);
    const long all = (long)(n / (N / 2)) + 1, frames = std::min(all, most);
    for (long m = 0; m < frames; m++) {
        const long at = (long)((double)m * (double)all / (double)frames) * (long)(N / 2) - (long)(N / 4);
        std::fill(P.begin(), P.end(), 0.0);
        for (int c = 0; c < C; c++) {
            for (long i = 0; i < (long)N; i++) t[(size_t)i] = at + i >= 0 && at + i < (long)n ? w[(size_t)c][(size_t)(at + i)] * win[(size_t)i] : 0.f;
            fft.forward(t.data(), X.data());
            for (size_t k = 0; k < K; k++) P[k] += power(X[k]);
        }
        fn(P);
        if (!(m & 63) && !step((double)m / (double)frames)) return false;
    }
    return true;
}

// running sums: the mean of v over [a, b)
struct Sums {
    std::vector<double> s;
    template <class T> void set(const T* v, size_t n) { s.resize(n + 1); s[0] = 0; for (size_t i = 0; i < n; i++) s[i + 1] = s[i] + (double)v[i]; }
    double mean(size_t a, size_t b) const { return (s[b] - s[a]) / (double)(b - a); }
};

// ---- texture and clarity ----
struct Tone {
    struct Band { size_t a, b; double hz; double lo = 0, span = 1, much = 0, g = 0; std::vector<float> hist; };
    std::vector<Band> bands;
    std::vector<int> bi; std::vector<float> bf;           // bin -> the band under it and the way to the next
    std::vector<size_t> f0, f1, c0, c1, e0, e1; std::vector<double> weight;
    size_t top = 0; double clarity, texture, up, down;
    std::vector<double> P, S, L, G, Q; Sums sl, sp, sq;

    Tone(size_t N, double sr, double clar, double tex) : clarity(clar), texture(tex) {
        const double hz = sr / (double)N; const size_t K = N / 2 + 1;
        top = std::min(K, (size_t)(20000 / hz) + 1);
        for (double f = 50; f < std::min(17500.0, sr * 0.47); f *= std::exp2(1.0 / 3)) {
            Band b; b.hz = f; b.a = (size_t)std::max(1L, std::lround(f * std::exp2(-1.0 / 6) / hz)); b.b = std::min(K, std::max(b.a + 1, (size_t)std::lround(f * std::exp2(1.0 / 6) / hz)));
            b.hist.assign(150, 0.f); bands.push_back(b);
        }
        bi.resize(top); bf.resize(top); weight.resize(top);
        for (auto* v : {&f0, &f1, &c0, &c1, &e0, &e1}) v->resize(top);
        for (size_t k = 0; k < top; k++) {
            const double f = std::max(1.0, (double)k * hz), pos = clampd(std::log2(f / 50) * 3, 0, (double)bands.size() - 1.001);
            bi[k] = (int)pos; bf[k] = (float)(pos - (int)pos);
            const auto box = [&](double part, size_t least, std::vector<size_t>& a, std::vector<size_t>& b) {
                const size_t r = std::max(least, (size_t)((double)k * part)); a[k] = k > r ? k - r : 0; b[k] = std::min(top, k + r + 1);
            };
            box(.012, 1, f0, f1); box(.22, 5, c0, c1); box(.35, 8, e0, e1);
            weight[k] = (.2 + .8 * sstep(std::log2(150.0), std::log2(1200.0), std::log2(f))) * (1 - .55 * sstep(std::log2(7000.0), std::log2(13000.0), std::log2(f))) * (1 - sstep(16000, 19500, f));
        }
        up = 1 - std::exp(-(double)(N / 4) / (sr * .05)); down = 1 - std::exp(-(double)(N / 4) / (sr * .006));
        P.resize(K); S.assign(K, 0.0); L.resize(top); G.resize(top); Q.resize(top);
    }
    void look(const std::vector<double>& p) {
        for (auto& b : bands) { double e = 0; for (size_t k = b.a; k < b.b; k++) e += p[k]; const double d = 10 * std::log10(e + 1e-14); if (d > -115) b.hist[(size_t)clampd(d + 120, 0, 149)] += 1; }
    }
    void looked() {                                       // each band's quiet end (its noise floor) and loud end
        for (auto& b : bands) {
            double all = 0, c = 0, lo = 0, hi = 0; for (float v : b.hist) all += v;
            if (all < 8) continue;
            bool l = false; for (size_t i = 0; i < b.hist.size(); i++) { c += b.hist[i]; if (!l && c >= all * .08) { lo = (double)i - 120; l = true; } if (c >= all * .92) { hi = (double)i - 120; break; } }
            b.lo = std::max(lo, hi - 60); b.span = std::max(1.0, hi - b.lo); b.much = push(texture, 6, 20) * clampd((b.span - 5) / 10, 0, 1);   // hardly moves: nothing hidden in it
        }
    }
    bool run(Frame& f, int C, double norm, bool sound) {
        if (!sound) { std::fill(S.begin(), S.end(), 0.0); for (auto& b : bands) b.g = 0; return false; }
        const size_t K = f.X[0].size();
        for (size_t k = 0; k < K; k++) { double p = power(f.X[0][k]); if (C > 1) p += power(f.X[1][k]); P[k] = p * norm; }
        std::fill(G.begin(), G.end(), 0.0);               // dB
        if (texture > 0) {
            for (auto& b : bands) {
                double e = 0; for (size_t k = b.a; k < b.b; k++) e += P[k];
                const double u = (10 * std::log10(e + 1e-14) - b.lo) / b.span, want = b.much * sstep(.06, .35, u) * (1 - sstep(.5, 1, u));
                b.g += (want < b.g ? down : up) * (want - b.g);
            }
            for (size_t k = 0; k < top; k++) G[k] = bands[(size_t)bi[k]].g * (1 - bf[k]) + bands[(size_t)bi[k] + 1].g * bf[k];
        }
        if (clarity > 0) {
            const double most = push(clarity, 5, 18), slope = push(clarity, .4, 1.1);
            for (size_t k = 0; k < top; k++) { S[k] += .6 * (P[k] - S[k]); L[k] = kLog2Db * (double)std::log2((float)(S[k] + 1e-13)); }
            sl.set(L.data(), top);
            for (size_t k = 0; k < top; k++) {
                double d = sl.mean(f0[k], f1[k]) - sl.mean(c0[k], c1[k]);
                d = d > 2 ? d - 2 : (d < -2 ? d + 2 : 0);  // small differences are grain, as a photo's sharpening threshold
                Q[k] = most * (double)std::tanh((float)(d * slope / most)) * weight[k];
                L[k] = P[k] * (double)std::exp2((float)(Q[k] / kLog2Db));
            }
            sp.set(P.data(), top); sq.set(L.data(), top);
            for (size_t k = 0; k < top; k++) {            // each region keeps its energy: only the contrast grows
                const double was = sp.mean(e0[k], e1[k]), is = sq.mean(e0[k], e1[k]);
                G[k] += Q[k] + (was > 1e-16 && is > 1e-16 ? clampd(kLog2Db * (double)std::log2((float)(was / is)), -most, most) : 0);
            }
        }
        for (int c = 0; c < C; c++) {
            for (size_t k = 0; k < top; k++) f.D[c][k] = f.X[c][k] * (std::exp2((float)(G[k] / (2 * kLog2Db))) - 1.f);
            std::fill(f.D[c].begin() + (long)top, f.D[c].end(), Cf());
        }
        return true;
    }
};

// ---- air ----
struct Air {
    double topHz = 0, slope = -12, hz; bool ok = false;
    size_t K, hi = 0, lo = 0, wide = 0, half = 1;         // the source: bins [hi - wide, hi); lo..hi: where the slope is read
    std::vector<double> mean, lf, fill, tilt, env, T; std::vector<int> from; long frames = 0; Sums s;
    static constexpr int PTS = 8;

    Air(size_t N, double sr) : hz(sr / (double)N), K(N / 2 + 1), mean(K, 0.0) {}
    void look(const std::vector<double>& p) { for (size_t k = 0; k < K; k++) mean[k] += p[k]; frames++; }

    // the real upper limit: the lowest place above 3 kHz where the level falls off a cliff and never comes back
    void findTop() {
        const double nyq = hz * (double)(K - 1); const int n = (int)(nyq / 50);
        Sums m; m.set(mean.data(), K); std::vector<double> D((size_t)n), above((size_t)n + 1, -300);
        const auto level = [&](double a, double b) { const size_t i = (size_t)clampd(a / hz, 0, (double)K - 2), j = (size_t)clampd(b / hz + 1, (double)i + 1, (double)K); return 10 * std::log10(m.mean(i, j) / (double)std::max(1L, frames) + 1e-20); };
        for (int i = 0; i < n; i++) D[(size_t)i] = level(i * 50 - 150, i * 50 + 150);
        for (int i = n; i-- > 0;) above[(size_t)i] = std::max(above[(size_t)i + 1], D[(size_t)i]);
        const double most = above[0]; topHz = 0;
        if (most < -110) return;                           // silence
        double under = -300; bool cliff = false;
        for (int i = 60; i + 10 < n; i++) {
            double b = 0; for (int j = i - 26; j < i - 4; j++) b += D[(size_t)j]; b /= 22;
            if (b > most - 110 && b > -150 && b - above[(size_t)i + 8] >= 15) { under = b - 6; cliff = true; break; }
        }
        if (!cliff) under = std::max(most - 100, -140.0);
        for (int i = n; i-- > 0;) if (D[(size_t)i] >= under) { topHz = i * 50; break; }
        topHz = std::min(topHz, nyq);
    }
    double fit(const double* db, double& at) const {      // a line through PTS levels against log2 f: the slope per octave, and the level at hi
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (int i = 0; i < PTS; i++) { const double x = lf[pt(i)] - lf[hi]; sx += x; sy += db[i]; sxx += x * x; sxy += x * db[i]; }
        const double b = clampd((PTS * sxy - sx * sy) / (PTS * sxx - sx * sx), -36, -3); at = (sy - b * sx) / PTS; return b;
    }
    size_t pt(int i) const { return lo + (hi - half - lo) * (size_t)i / (PTS - 1); }
    double box(const Sums& q, size_t k) const { return q.mean(k > half ? k - half : 0, std::min(K, k + half + 1)); }

    void plan(double amount) {
        findTop();
        const double nyq = hz * (double)(K - 1);
        if (topHz < 3000 || topHz > nyq * 0.955) return;   // nothing to build from, or no room
        half = std::max((size_t)2, (size_t)(350 / hz)); hi = (size_t)((topHz - 350) / hz); lo = std::max((size_t)(topHz * .5 / hz), half + 1);
        wide = ((size_t)(std::min(topHz * .45, 9000.0) / hz)) & ~(size_t)3;   // whole steps of 4 bins: a pure shift, in step from frame to frame
        lf.resize(K); fill.assign(K, 0.0); tilt.assign(K, 0.0); from.assign(K, 0); env.assign(K, 0.0); T.assign(K, 0.0);
        for (size_t k = 0; k < K; k++) lf[k] = std::log2(std::max(0.5, (double)k) * hz);
        for (double& v : mean) v /= (double)frames;
        s.set(mean.data(), K);
        double db[PTS], at; for (int i = 0; i < PTS; i++) db[i] = 10 * std::log10(box(s, pt(i)) + 1e-20);
        slope = fit(db, at);
        for (size_t k = hi; k < K; k++) {
            const double f = (double)k * hz, ultra = std::max(0.0, lf[k] - std::log2(20000.0));
            const double t = std::exp2((at + slope * (lf[k] - lf[hi])) / kLog2Db);
            fill[k] = std::sqrt(clampd(1 - s.mean(k > 2 ? k - 2 : 0, std::min(K, k + 3)) / t, 0, 1)) * sstep(0, 1, (f - (double)hi * hz) / 150);   // only what is missing
            const double push3 = amount > 1 ? (amount - 1) * 6 * (1 - sstep(20000, 28000, f)) : 0;   // pushed: louder where it is heard, not above
            tilt[k] = (amount < 1 ? 20 * std::log10(amount) : push3) - 18 * ultra;
            from[k] = (int)(k - ((k - hi) / wide + 1) * wide);
        }
        ok = true;
    }
    bool run(Frame& f, int C, double norm, bool sound) {
        if (!sound) return false;
        const size_t a = std::min(lo, hi - wide), a0 = a > half + 1 ? a - half - 1 : 0;
        for (size_t k = 0; k < K; k++) env[k] = 0;
        for (size_t k = a0; k < std::min(K, hi + half + 1); k++) { double p = power(f.X[0][k]); if (C > 1) p += power(f.X[1][k]); env[k] = p * norm; }
        s.set(env.data(), K);
        double db[PTS], at, all = 0; for (int i = 0; i < PTS; i++) { const double e = box(s, pt(i)); all = std::max(all, e); db[i] = 10 * std::log10(e + 1e-20); }
        if (all < 1e-18) return false;
        const double now = fit(db, at), sl = .5 * (now + slope);
        for (size_t k = hi - wide; k < hi; k++) T[k] = 1 / (s.mean(k > half ? k - half : 0, std::min(hi, k + half + 1)) + 1e-20);   // flattens the source
        for (int c = 0; c < C; c++) std::fill(f.D[c].begin(), f.D[c].end(), Cf());
        for (size_t k = hi; k + 1 < K; k++) {
            if (fill[k] <= 0) continue;
            const double want = std::exp2((float)((at + sl * (lf[k] - lf[hi]) + tilt[k]) / kLog2Db));
            const float g = (float)(fill[k] * std::min(4.0, std::sqrt(want * T[(size_t)from[k]])));
            for (int c = 0; c < C; c++) f.D[c][k] = f.X[c][(size_t)from[k]] * g;
        }
        return true;
    }
};

inline double truePeakDb(const float* const* x, int C, size_t n) {
    double m = 0;
    for (int c = 0; c < C; c++) { TruePeak t; for (size_t i = 0; i < n + TruePeak::DELAY; i++) { const double p = t.push(i < n ? x[c][i] : 0); if (p > m) m = p; } }
    return m > 1e-12 ? gainToDb(m) : -240;
}

inline float clean(float x) { return !std::isfinite(x) ? 0.f : std::min(1e6f, std::max(-1e6f, x)); }
inline double dcOf(const float* x, size_t n) {            // less than -60 dB is not worth the rounding
    double s = 0; for (size_t i = 0; i < n; i++) s += clean(x[i]);
    const double m = n ? s / (double)n : 0; return std::fabs(m) > 1e-3 ? (double)(float)m : 0;
}
// a copy of in[start, start + n) without the sound's DC; a broken sample counts as silence
inline Work take(const float* const* in, const DetailPlan& pl, size_t start, size_t n) {
    Work w((size_t)pl.channels);
    for (int c = 0; c < pl.channels; c++) { auto& v = w[(size_t)c]; v.resize(n); const float m = (float)pl.dc[c]; for (size_t i = 0; i < n; i++) v[i] = clean(in[c][start + i]) - m; }
    return w;
}
inline bool look(const Work& w, size_t n, bool texture, bool air, DetailPlan& pl, const Step& step) {
    const size_t N = fftSize(pl.rate); Tone t(N, pl.rate, 0, 1); Air a(N, pl.rate);
    if (!survey(w, n, N, 4000, step, [&](const std::vector<double>& p) { if (texture) t.look(p); if (air) a.look(p); })) return false;
    if (texture) { pl.levels.clear(); for (auto& b : t.bands) pl.levels.push_back(b.hist); }
    if (air) { pl.mean = a.mean; pl.looks = a.frames; }
    return true;
}
inline bool toneStage(Work& w, size_t n, const DetailPlan& pl, double clarity, double texture, const Step& step) {
    const size_t N = fftSize(pl.rate); const double norm = kPi * kPi / ((double)N * (double)N);   // a full-scale sine reads 1 through the sine window
    Tone t(N, pl.rate, clarity, texture); const int C = (int)w.size();
    if (texture > 0) { for (size_t i = 0; i < t.bands.size() && i < pl.levels.size(); i++) t.bands[i].hist = pl.levels[i]; t.looked(); }
    return spectralStage(w, n, N, step, [&](Frame& f, bool sound) { return t.run(f, C, norm, sound); });
}
inline bool airStage(Work& w, size_t n, const DetailPlan& pl, double amount, double gain, DetailReport& rep, const Step& step) {
    const size_t N = fftSize(pl.rate); const double norm = kPi * kPi / ((double)N * (double)N);
    Air a(N, pl.rate); a.mean = pl.mean; a.frames = pl.looks; for (double& v : a.mean) v *= gain * gain;   // the sound as the loudness match left it
    a.plan(amount); rep.topHz = a.topHz; rep.airAdded = a.ok; const int C = (int)w.size();
    return !a.ok || spectralStage(w, n, N, step, [&](Frame& f, bool sound) { return a.run(f, C, norm, sound); });
}

}  // namespace detail_impl

// where the sound in a file really ends, in Hz (0 = silence): "this file stops at 16.0 kHz"
inline double detectTopHz(const float* const* in, int channels, size_t frames, double rate) {
    using namespace detail_impl;
    if (channels < 1 || !frames || !(rate >= 8000)) return 0;
    Work w; for (int c = 0; c < std::min(channels, 2); c++) { w.emplace_back(in[c], in[c] + frames); for (float& v : w.back()) if (!std::isfinite(v)) v = 0; }
    const size_t N = fftSize(rate); Air a(N, rate);
    survey(w, frames, N, 2500, [](double) { return true; }, [&](const std::vector<double>& p) { a.look(p); });
    a.findTop(); return a.topHz;
}

// one or two channels; out[c] may be in[c]. false: stopped by progress (or a wrong argument), out is untouched
inline bool processDetail(const float* const* in, float* const* out, int channels, size_t frames, double rate, const DetailSettings& set,
                          DetailReport* report = nullptr, const DetailProgress& progress = {}) {
    using namespace detail_impl;
    if (channels < 1 || channels > 2 || !(rate >= 8000 && rate <= 800000) || !in || !out) return false;
    const int C = channels; const size_t n = frames;
    const double clarity = ctl(set.clarity), sharpen = ctl(set.sharpen), air = ctl(set.air), texture = ctl(set.texture), warmth = ctl(set.warmth), crunch = ctl(set.crunch);
    const bool shape = clarity > 0 || sharpen > 0 || texture > 0 || warmth > 0 || crunch > 0;
    DetailReport rep; DetailPlan pl;
    const double cost[5] = {(sharpen > 0) * 1.0 + (warmth > 0) * .5 + (crunch > 0) * 1.0 + (texture > 0 || air > 0) * .3, (clarity > 0) * 1.0 + (texture > 0) * .7, shape ? .3 : 0, air > 0 ? 1.0 : 0, .5};
    double total = 0, done = 0; for (double c : cost) total += c;
    const auto part = [&](int i, double a, double b) -> Step { return [&, i, a, b](double p) { return !progress || progress((float)std::min(1.0, (done + cost[i] * (a + (b - a) * p)) / total)); }; };
    if (progress && !progress(0.f)) return false;

    if ((!shape && !(air > 0)) || !n) {
        for (int c = 0; c < C; c++) if (n && out[c] != in[c]) std::memmove(out[c], in[c], n * sizeof(float));
        if (report) {
            rep.lufsIn = rep.lufsOut = integratedLufs(in[0], C > 1 ? in[1] : nullptr, n, rate); rep.truePeakInDb = rep.truePeakOutDb = n ? truePeakDb(in, C, n) : -240; *report = rep;
        }
        if (progress) progress(1.f);
        return true;
    }
    // work on a copy without its DC, which goes back in at the end
    pl.rate = rate; pl.frames = n; pl.channels = C;
    for (int c = 0; c < C; c++) pl.dc[c] = dcOf(in[c], n);
    Work w = take(in, pl, 0, n);
    const float* wp[2] = {w[0].data(), C > 1 ? w[1].data() : nullptr};
    rep.lufsIn = integratedLufs(wp[0], wp[1], n, rate); rep.truePeakInDb = truePeakDb(in, C, n);
    if ((texture > 0 || air > 0) && !look(w, n, texture > 0, air > 0, pl, part(0, 0, .3))) return false;
    const double split = crunch > 0 ? (sharpen > 0 || warmth > 0 ? .65 : .3) : 1;
    if (sharpen > 0 || warmth > 0) if (!timeStage(w, n, rate, sharpen, warmth, part(0, .3, split))) return false;
    if (crunch > 0) if (!crunchStage(w, n, rate, crunch, part(0, split, 1))) return false;
    done += cost[0];
    if (clarity > 0 || texture > 0) if (!toneStage(w, n, pl, clarity, texture, part(1, 0, 1))) return false;
    done += cost[1];
    if (shape && set.matchLoudness) {
        const double now = integratedLufs(wp[0], wp[1], n, rate);
        if (now > kNoLoudness && rep.lufsIn > kNoLoudness) {
            rep.trimDb = clampd(rep.lufsIn - now, -24, 12); const float g = (float)dbToGain(rep.trimDb);
            for (auto& v : w) for (float& x : v) x *= g;
        }
    }
    done += cost[2];
    if (air > 0 && !airStage(w, n, pl, air, dbToGain(rep.trimDb), rep, part(3, 0, 1))) return false;
    done += cost[3];
    rep.lufsOut = integratedLufs(wp[0], wp[1], n, rate);
    if (progress && !progress((float)((done + .25) / total))) return false;
    for (int c = 0; c < C; c++) { const double d = pl.dc[c]; for (float& x : w[(size_t)c]) x = std::isfinite(x) ? (float)(x + d) : (float)d; }
    rep.truePeakOutDb = truePeakDb(wp, C, n);
    for (int c = 0; c < C; c++) std::memcpy(out[c], wp[c], n * sizeof(float));
    if (report) *report = rep;
    if (progress) progress(1.f);
    return true;
}

// the look over the whole sound that every window needs. false: stopped, or a wrong argument
inline bool planDetail(const float* const* in, int channels, size_t frames, double rate, DetailPlan& plan, const DetailProgress& progress = {}) {
    using namespace detail_impl;
    plan = DetailPlan();
    if (channels < 1 || channels > 2 || !frames || !(rate >= 8000 && rate <= 800000) || !in) return false;
    DetailPlan pl; pl.rate = rate; pl.frames = frames; pl.channels = channels;
    for (int c = 0; c < channels; c++) pl.dc[c] = dcOf(in[c], frames);
    const Work w = take(in, pl, 0, frames);
    if (!look(w, frames, true, true, pl, [&](double p) { return !progress || progress((float)p); })) return false;
    plan = std::move(pl); return true;
}

// out[c][0..count) = what processDetail makes of in[c][start..start + count); in is the whole sound the plan was made from.
// trimDb: the loudness gain (0 = none, DetailReport::trimDb of a whole render to match it). Nothing is measured but topHz and airAdded.
inline bool processDetailWindow(const float* const* in, float* const* out, size_t start, size_t count, const DetailPlan& plan, const DetailSettings& set,
                                double trimDb = 0, DetailReport* report = nullptr, const DetailProgress& progress = {}) {
    using namespace detail_impl;
    if (!plan.ok() || !in || !out || start > plan.frames || count > plan.frames - start) return false;
    const double clarity = ctl(set.clarity), sharpen = ctl(set.sharpen), air = ctl(set.air), texture = ctl(set.texture), warmth = ctl(set.warmth), crunch = ctl(set.crunch), sr = plan.rate;
    DetailReport rep; rep.trimDb = trimDb;
    // room before and after for everything that remembers or looks ahead, from a place where the frames and the gain steps of the whole render start too
    const size_t N = fftSize(sr), grid = N / 4 * (size_t)std::max(1, (int)std::lround(sr / 12000));
    const size_t before = (size_t)(sr * 1.2) + 2 * N, after = (size_t)(sr * .15) + 2 * N;
    const size_t a = start > before ? (start - before) / grid * grid : 0, b = std::min(plan.frames, start + count + after), n = b - a;
    Work w = take(in, plan, a, n);
    const auto part = [&](double from, double to) -> Step { return [&, from, to](double p) { return !progress || progress((float)(from + (to - from) * p)); }; };
    if (sharpen > 0 || warmth > 0) if (!timeStage(w, n, sr, sharpen, warmth, part(0, crunch > 0 ? .2 : .35))) return false;
    if (crunch > 0) if (!crunchStage(w, n, sr, crunch, part(.2, .35))) return false;
    if (clarity > 0 || texture > 0) if (!toneStage(w, n, plan, clarity, texture, part(.35, .7))) return false;
    const double gain = dbToGain(trimDb);
    if (trimDb != 0) for (auto& v : w) for (float& x : v) x *= (float)gain;
    if (air > 0 && !airStage(w, n, plan, air, gain, rep, part(.7, 1))) return false;
    for (int c = 0; c < plan.channels; c++) for (size_t i = 0; i < count; i++) { const float x = w[(size_t)c][start - a + i]; out[c][i] = std::isfinite(x) ? (float)(x + plan.dc[c]) : (float)plan.dc[c]; }
    if (report) *report = rep;
    return true;
}

}  // namespace dsp
}  // namespace al
