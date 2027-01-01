// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "../core/webnodes.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>

namespace al::howl {

constexpr int inputs = 8, maxWindow = 16384;
constexpr double pi = 3.14159265358979323846;
constexpr float minHz = 120.f;
constexpr int probeDb = -3;
struct Setting { float hz = 0; int input = -1, db = 0; };
struct Memory { std::array<float, 16> hz{}; };
enum class Action { Warn, Cut, Deepen, Release, Return };
struct Event { Action action; Setting cut; };

// A unity-peak band-pass subtracted from the monitor signal. Centre gain is
// exactly the requested gain. The dry path has no delay and zero cut is unity.
class Notch {
public:
    void set(Setting cut, double rate) {
        if (cut.hz > 0 && cut.hz != hz) {
            hz = cut.hz;
            const double w = 2 * pi * hz / rate, alpha = std::sin(w) / 64;
            b = alpha / (1 + alpha);
            a1 = -2 * std::cos(w) / (1 + alpha);
            a2 = (1 - alpha) / (1 + alpha);
            z1 = z2 = mix = 0;
        }
        target = 1 - std::pow(10., cut.db / 20.);
        if (cut.db) testing = cut.db == probeDb;
        const double seconds = target > mix ? .012 : testing ? .04 : .6;
        glide = 1 - std::exp(-1 / (rate * seconds));
    }
    float tick(float x) {
        if (target == 0 && mix < 1e-5) { mix = z1 = z2 = 0; return x; }
        if (!std::isfinite(x)) x = 0;
        mix += (target - mix) * glide;
        const double band = b * x + z1;
        z1 = z2 - a1 * band;
        z2 = -b * x - a2 * band;
        return x - static_cast<float>(mix * band);
    }
    bool active() const { return target > 0 || mix >= 1e-5; }

private:
    double hz = 0, b = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double target = 0, mix = 0, glide = 0;
    bool testing = false;
};

// Stereo sample-peak limiter for the speaker pair. Immediate attack leaves
// no unprotected first sample, and both channels share one gain.
class PeakCeiling {
public:
    static constexpr float level = .5011872f;  // -6 dBFS

    void process(float* left, float* right, int frames, double rate, bool active) {
        if (!active && gain == 1) return;
        if (rate != sr) {
            sr = rate;
            if (active) gain = 1;
            release = 1 - std::exp(-1 / (.06 * rate));
        }
        for (int i = 0; i < frames; ++i) {
            if (!active && gain == 1) break;
            const float l = std::isfinite(left[i]) ? left[i] : 0.f;
            const float r = std::isfinite(right[i]) ? right[i] : 0.f;
            const float peak = active ? std::max(std::abs(l), std::abs(r)) : 0.f;
            if (peak <= level && gain == 1) {
                left[i] = l;
                right[i] = r;
                continue;
            }
            const double needed = peak > level ? double(level) / peak : 1.;
            gain = std::min(needed, gain + release * (1 - gain));
            if (needed == 1 && gain > .99999) gain = 1;
            left[i] = static_cast<float>(l * gain);
            right[i] = static_cast<float>(r * gain);
        }
    }

private:
    double sr = 0, release = 0, gain = 1;
};

struct Window {
    std::array<std::array<float, maxWindow>, inputs + 2> samples;
    uint64_t epoch = 0;
    unsigned mask = 0;
    int size = 0;
    double rate = 0;
    bool continuous = true, probing = false;
};

// One window writer (device), one reader (existing meter thread). A late
// reader loses a window, never holds up a callback.
class Feed {
public:
    void reset() { pos = 0; }
    void push(uint64_t epoch, unsigned mask, double rate, const float* dry, const float* left, const float* right, int frames,
              bool probing = false) {
        const int n = rate <= 64000 ? 4096 : rate <= 128000 ? 8192 : maxWindow;
        for (int i = 0; i < frames; ++i) {
            const auto w = write.load(std::memory_order_relaxed);
            if (pos == 0 && w - read.load(std::memory_order_acquire) == windows.size()) {
                dropped = true;
                return;
            }
            Window& f = windows[w % windows.size()];
            if (pos == 0) f.probing = probing;
            else if (i == 0 && !probing) f.probing = false;
            for (int ch = 0; ch < inputs; ++ch)
                if (mask & (1u << ch)) f.samples[ch][pos] = dry[i * inputs + ch];
            f.samples[inputs][pos] = left[i];
            f.samples[inputs + 1][pos] = right[i];
            if (++pos == n) {
                f.epoch = epoch; f.mask = mask; f.rate = rate; f.size = n;
                f.continuous = !dropped;
                dropped = false;
                write.store(w + 1, std::memory_order_release);
                pos = 0;
            }
        }
    }
    template<class Fn> bool pop(Fn&& fn) {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        fn(windows[r % windows.size()]);
        read.store(r + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<Window, 3> windows{};
    std::atomic<uint64_t> read{0}, write{0};
    int pos = 0;
    bool dropped = false;
};

class Detector {
    using Complex = std::complex<float>;
    struct Tone {
        float hz = 0, power = 0, highPower = 0, start = 0, seconds = 0;
        std::array<float, 6> levels{};
        int count = 0;
        int bin = 0;
        Complex previous{};
        std::array<Complex, 2> cross{};
        std::array<float, 2> weight{};
        bool warned = false, rising = false;
    };

public:
    void forgetEvidence() { tones = {}; probe = {}; }
    Setting setting() const { return cut; }
    Setting monitorSetting() const { return probe.db ? probe : cut; }
    void reset() { forgetEvidence(); cut = {}; quiet = sinceCut = lastPower = 0; returns = 0; armedAgain = false; }

    template<class Report> void run(const Window& f, const Memory& memory, Report&& report) {
        if (!f.continuous) {
            forgetEvidence();
            quiet = 0;
        }
        if (f.probing && !probe.db) return;  // queued windows from a cancelled probe
        const int n = f.size;
        if (!fft || fft->size() != static_cast<unsigned>(n)) {
            fft = std::make_unique<cr::FFTFrame>(n);
            for (int i = 0; i < n; ++i) taper[i] = static_cast<float>(.5 - .5 * std::cos(2 * pi * i / n));
        }
        const float binHz = static_cast<float>(f.rate / n), dt = 1.f / binHz;
        if (probe.db) {
            runProbe(f, binHz, dt, report);
            return;
        }
        const int low = std::max(5, static_cast<int>(std::lround(minHz / binHz)));
        const int high = std::min(n / 2 - 6, static_cast<int>(9000 / binHz));
        for (int side = 0; side < 2; ++side) {
            transform(f.samples[inputs + side].data(), n);
            for (int k = low; k <= high; ++k) output[side][k] = spectrum(k);
        }

        float atCut = 0;
        for (int ch = 0; ch < inputs; ++ch) {
            Tone& t = tones[ch];
            if (!(f.mask & (1u << ch))) { t = {}; continue; }
            transform(f.samples[ch].data(), n);
            power[0] = 0;  // the lowest searched peak can look back to bin zero
            for (int k = 1; k < n / 2; ++k) power[k] = std::norm(spectrum(k));
            if (ch == cut.input) {
                const int k = static_cast<int>(std::lround(cut.hz / binHz));
                atCut = std::max({power[k - 1], power[k], power[k + 1]});
            }
            const int peak = static_cast<int>(std::max_element(power.begin() + low, power.begin() + high + 1) - power.begin());
            const float p = power[peak];
            float nearby = 0, harmonics = 0;
            for (int d = 3; d <= 5; ++d) nearby = std::max({nearby, power[peak - d], power[peak + d]});
            for (int h = 2; h <= 5; ++h)
                for (int d = -h; d <= h && h * peak + d < n / 2; ++d)
                    harmonics = std::max(harmonics, power[h * peak + d]);
            // Look for both overtones and a lower fundamental (the loudest
            // partial of a sung note is not always its fundamental).
            for (int h = 2; h <= 4; ++h)
                for (int k = std::max(1, peak / h - 1); k <= peak / h + 1; ++k)
                    harmonics = std::max(harmonics, power[k]);
            if (!(p > 1e-8f && p > 32 * nearby)) { t = {}; continue; }

            const float a = std::log(std::max(1e-20f, power[peak - 1]));
            const float b = std::log(p);
            const float c = std::log(std::max(1e-20f, power[peak + 1]));
            const float curvature = a - 2 * b + c;
            float hz = (peak + (curvature < 0 ? std::clamp(.5f * (a - c) / curvature, -.5f, .5f) : 0)) * binHz;
            const Complex in = spectrum(peak);
            // Around the floor, use phase advance to remove the bias from
            // the Hann peak estimate. Consecutive windows are one FFT apart.
            if (t.bin == peak && std::abs(hz - minHz) < .5f * binHz) {
                const float exactBin = peak + std::arg(in * std::conj(t.previous)) / static_cast<float>(2 * pi);
                hz = (exactBin + std::round(hz / binHz - exactBin)) * binHz;
                // The nearby negative-frequency image of a real tone leaves
                // a small phase error even at exactly 120 Hz.
                if (std::abs(hz - minHz) <= .001f) hz = minHz;
            }
            if (hz < minHz) {
                t = {};
                t.bin = peak;
                t.previous = in;
                continue;
            }
            if (t.seconds == 0 || std::abs(t.hz - hz) > .12f * binHz ||
                (p < .65f * t.highPower && t.power < .65f * t.highPower)) {
                t = {};
                t.hz = hz;
            }
            // Clipping can add harmonics to an already warned tone.
            if (!t.warned && p <= 32 * harmonics) { t = {}; continue; }
            t.highPower = std::max(t.highPower, std::min(p, t.power));
            if (t.count == static_cast<int>(t.levels.size())) {
                for (int i = 1; i < t.count; ++i) t.levels[i - 1] = t.levels[i];
                --t.count;
            }
            t.levels[t.count++] = b;
            t.rising = t.count >= 3 && fitsRise(t);
            if (!t.warned && (t.seconds == 0 || (t.count >= 4 && !t.rising))) {
                t.seconds = 0;
                t.start = p;
                t.levels[0] = b;
                t.count = 1;
            }
            t.seconds += dt;
            t.power = p;
            t.bin = peak;
            t.previous = in;
            for (int s = 0; s < 2; ++s) {
                const Complex out = output[s][peak];
                const Complex xy = in * std::conj(out);
                const float weight = std::abs(xy);
                if (std::norm(out) < 1e-9f) { t.cross[s] = {}; t.weight[s] = 0; continue; }
                t.cross[s] = .7f * t.cross[s] + .3f * (xy / weight);
                t.weight[s] = .7f * t.weight[s] + .3f;
            }
            if (t.warned && !coherent(t)) t = {};
        }

        if (cut.input >= 0) {
            const Tone& t = tones[cut.input];
            const bool ringing = coherent(t) && std::abs(t.hz - cut.hz) < .55f * binHz && t.power > 1e-7f;
            sinceCut += dt;
            if (ringing) {
                if (cut.db && sinceCut > .24f && t.seconds >= .23f && t.rising && t.power > lastPower * 1.8f && cut.db > -18) {
                    cut.db -= 3;
                    sinceCut = 0;
                    lastPower = t.power;
                    report(Event{Action::Deepen, cut});
                } else lastPower = std::min(lastPower, t.power);
                quiet = 0;
            } else if (atCut < 1e-7f) {
                quiet += dt;
                if (quiet >= 1.5f + returns && cut.db) {
                    cut.db = 0;
                    armedAgain = true;
                    report(Event{Action::Release, cut});
                }
                if (quiet >= 7 + returns) { cut = {}; returns = 0; }
            } else quiet = 0;
            if (cut.db) return;
        }

        for (int ch = 0; ch < inputs; ++ch) {
            Tone& t = tones[ch];
            if (!coherent(t)) continue;
            const bool returning = armedAgain && cut.input == ch && std::abs(t.hz - cut.hz) < .5f * binHz;
            const bool known = returning || std::any_of(memory.hz.begin(), memory.hz.end(), [&](float hz) {
                return std::abs(t.hz - hz) < .5f * binHz;
            });
            if (t.rising && t.seconds >= .23f && t.power >= 1.8f * t.start && !t.warned) {
                if (!returning) report(Event{Action::Warn, {t.hz, ch, 0}});
                t.warned = true;
                continue;
            }
            if (t.warned && t.seconds >= (known ? .34f : .45f) && t.power >= 1e-6f &&
                t.power >= .65f * t.highPower && (!t.rising || t.power >= 4.f * t.start)) {
                probe = {t.hz, ch, probeDb};
                probePower = std::min(t.power, t.highPower);
                probeWait = probeTime = 0;
                probeDrops = 0;
                probeReturning = returning;
                break;
            }
        }
    }

private:
    template<class Report> void runProbe(const Window& f, float binHz, float dt, Report& report) {
        if (!(f.mask & (1u << probe.input))) { forgetEvidence(); return; }
        probeWait += dt;
        if (f.probing) {
            probeTime += dt;
            transform(f.samples[probe.input].data(), f.size);
            const int k = static_cast<int>(std::lround(probe.hz / binHz));
            const float p = std::max({std::norm(spectrum(k - 1)), std::norm(spectrum(k)), std::norm(spectrum(k + 1))});
            // Look for a sustained drop in the raw mic after reducing
            // only its monitor return. A steady dB rise is ambiguous.
            if (p <= .16f * probePower) ++probeDrops;  // about 8 dB down
            else probeDrops = 0;
            if (probeDrops >= 2) {
                const Action action = probeReturning ? Action::Return : Action::Cut;
                cut = {probe.hz, probe.input, -6};
                quiet = sinceCut = 0;
                lastPower = p;
                returns = probeReturning ? std::min(returns + 1, 4) : 0;
                armedAgain = false;
                forgetEvidence();
                report(Event{action, cut});
                return;
            }
        } else probeDrops = 0;
        if (probeTime >= .45f || probeWait >= .65f) forgetEvidence();
    }

    static bool fitsRise(const Tone& t) {
        // Fit log power against window number. With enough samples, one
        // noisy reading can be left out without breaking the run.
        const int omissions = t.count >= 4 ? t.count : 0;
        for (int skip = -1; skip < omissions; ++skip) {
            float x = 0, y = 0, xx = 0, xy = 0;
            const int count = t.count - (skip >= 0 ? 1 : 0);
            for (int i = 0; i < t.count; ++i) {
                if (i == skip) continue;
                const float level = t.levels[i] - t.levels[0];
                x += i;
                y += level;
                xx += i * i;
                xy += i * level;
            }
            const float slope = (count * xy - x * y) / (count * xx - x * x);
            if (slope < .035f) continue;  // allow a little error around 4% power rise per window
            const float intercept = (y - slope * x) / count;
            bool fits = true;
            for (int i = 0; i < t.count; ++i) {
                if (i != skip && std::abs(t.levels[i] - t.levels[0] - intercept - slope * i) > .06f) {
                    fits = false;
                    break;
                }
            }
            if (fits) return true;  // absolute tolerance of about 0.26 dB
        }
        return false;
    }

    static bool coherent(const Tone& t) {
        for (int s = 0; s < 2; ++s)
            if (t.weight[s] > .62f && std::abs(t.cross[s]) > .88f * t.weight[s]) return true;
        return false;
    }
    void transform(const float* x, int n) {
        for (int i = 0; i < n; ++i) scratch[i] = std::isfinite(x[i]) ? x[i] * taper[i] / n : 0.f;
        fft->doFFT(scratch.data());
    }
    Complex spectrum(int k) { return {fft->real()[k], fft->imag()[k]}; }

    std::unique_ptr<cr::FFTFrame> fft;
    std::array<float, maxWindow> taper, scratch;
    std::array<float, maxWindow / 2> power;
    std::array<std::array<Complex, maxWindow / 2>, 2> output;
    std::array<Tone, inputs> tones{};
    Setting cut, probe;
    float quiet = 0, sinceCut = 0, lastPower = 0;
    float probePower = 0, probeWait = 0, probeTime = 0;
    int returns = 0, probeDrops = 0;
    bool armedAgain = false, probeReturning = false;
};

}  // namespace al::howl
