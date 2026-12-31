// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Several sound cards in step (Ilja, 27 Dec 2026: "multiple sound cards, have a framework that you can sync them up"). One card leads:
// the song is made at its pace. Every other card has a crystal of its own, a few parts in a hundred thousand off, so it reads the same
// sound a little faster or slower and stays with it: Feed holds the last second or so of what the leader played, a Follower reads from
// it at its own card's pace and rate.
// Both are told the time (seconds on one clock), so a check can run them in pretend time. push() on the leader's thread, pull() on each
// follower's own; no lock, no allocation.
//
// How a Follower stays: the time of the leader's last block says which sample it plays right now; the difference to the sample read
// here goes through a low-pass (callbacks come up to a few ms early or late) into a slow second-order loop (4 s) that bends the read
// speed by 0.2 % at most. The first half second is silent: it listens, jumps to the right place once and fades in.
#pragma once
#include "al_sincread.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace al {
namespace follow {

struct Feed {
    static constexpr int64_t SIZE = 1 << 18;                       // 2.7 s at 96 kHz
    Feed() : l((size_t)SIZE), r((size_t)SIZE) {}
    // X (may be null): MORE more channels beside left and right, once more() has made room for them
    void push(const float* L, const float* R, int n, double now, double rate, const float* const* X = nullptr) {
        const int64_t w = end.load(std::memory_order_relaxed);
        for (int i = 0; i < n; i++) { l[(size_t)((w + i) & (SIZE - 1))].store(L[i], std::memory_order_relaxed); r[(size_t)((w + i) & (SIZE - 1))].store(R[i], std::memory_order_relaxed); }
        if (const int m = nx.load(std::memory_order_acquire)) for (int c = 0; c < m; c++) for (int i = 0; i < n; i++) x[c][(size_t)((w + i) & (SIZE - 1))].store(X ? X[c][i] : 0.f, std::memory_order_relaxed);
        gen.fetch_add(1, std::memory_order_acq_rel);                // odd: being written
        at.store(now, std::memory_order_relaxed); from.store(w, std::memory_order_relaxed); sr.store(rate, std::memory_order_relaxed);
        gen.fetch_add(1, std::memory_order_acq_rel);
        end.store(w + n, std::memory_order_release);
    }
    struct Clock { double at = 0, rate = 0; int64_t from = 0; bool ok = false; };
    Clock clock() const {
        for (int k = 0; k < 8; k++) {
            const uint32_t g = gen.load(std::memory_order_acquire); if (g & 1) continue;
            const Clock c{at.load(std::memory_order_relaxed), sr.load(std::memory_order_relaxed), from.load(std::memory_order_relaxed), g > 0};
            std::atomic_thread_fence(std::memory_order_acquire);
            if (gen.load(std::memory_order_relaxed) == g) return c;
        }
        return {};
    }
    float left(int64_t i) const { return l[(size_t)(i & (SIZE - 1))].load(std::memory_order_relaxed); }
    float right(int64_t i) const { return r[(size_t)(i & (SIZE - 1))].load(std::memory_order_relaxed); }
    static constexpr int MORE = 8;
    void more() { if (nx.load()) return; for (auto& v : x) v = std::vector<std::atomic<float>>((size_t)SIZE); nx.store(MORE, std::memory_order_release); }   // not on a sound thread; never taken away
    float extra(int c, int64_t i) const { return x[c][(size_t)(i & (SIZE - 1))].load(std::memory_order_relaxed); }
    std::atomic<int> nx{0};                                         // how many more channels it holds: 0 or MORE
    std::atomic<int64_t> end{0};                                    // samples ever written
private:
    std::vector<std::atomic<float>> l, r, x[MORE];
    std::atomic<uint32_t> gen{0}; std::atomic<double> at{0}, sr{0}; std::atomic<int64_t> from{0};
};

struct Follower {
    enum State { waiting, finding, inStep };                       // no sound comes from the leader; listening for the right place; playing
    std::atomic<double> lag{0.03};                                 // seconds behind the leader's block it reads: what makes both sound at once
    std::atomic<float> gain{1};
    std::atomic<int> state{waiting}; std::atomic<double> ppm{0}, off{0}; std::atomic<uint32_t> gaps{0};   // ppm: how far the two crystals are apart; off: seconds beside its place

    // heard(p): may the content's sample p be heard on this card (lining up: one card after the other)
    // where (may be null, n long, filled with -1 by the caller): which sample of the content each sample played is
    // X, nx: the feed's further channels, read the same way (n long each, filled with silence by the caller)
    template <class Heard> void pull(const Feed& f, float* L, float* R, int n, double now, double rate, Heard&& heard, int64_t* where = nullptr, float* const* X = nullptr, int nx = 0) {
        const Feed::Clock c = f.clock(); const double nLag = lag.load(std::memory_order_relaxed);
        if (!c.ok || !(c.rate > 0) || now - c.at > .3 || nLag * c.rate > Feed::SIZE / 2) { rest(L, R, n); return; }
        const double want = c.from + (now - c.at - nLag) * c.rate, dt = n / rate;
        if (state.load(std::memory_order_relaxed) == waiting || c.rate != wasRate || rate != ownRate) {
            wasRate = c.rate; ownRate = rate; pos = want; sum = 0; seen = 0; held = 0; low = 0; fade = 0; lagNow = nLag;
            if (state.load(std::memory_order_relaxed) != finding) bend = 0;
            state.store(finding, std::memory_order_relaxed);
        }
        if (std::fabs(nLag - lagNow) > 1e-7) { sum = 0; seen = 0; held = 0; fade = 0; pos = want; lagNow = nLag; low = 0; state.store(finding, std::memory_order_relaxed); }   // another place: silent on the way
        const double base = c.rate / rate; double err = (want - pos) / c.rate;
        if (state.load(std::memory_order_relaxed) == finding) {
            sum += err; seen++; held += dt; pos += n * base * (1 + bend);
            std::memset(L, 0, sizeof(float) * (size_t)n); std::memset(R, 0, sizeof(float) * (size_t)n);
            if (held >= .5) { pos += sum / seen * c.rate; state.store(inStep, std::memory_order_relaxed); }
            return;
        }
        low += (err - low) * std::min(1.0, dt / .5);
        off.store(low, std::memory_order_relaxed);
        if (std::fabs(err) > .25 || std::fabs(low) > .03) { state.store(waiting, std::memory_order_relaxed); gaps.fetch_add(1, std::memory_order_relaxed); rest(L, R, n); return; }
        constexpr double W = .25;                                   // the loop: 1 / 4 s, critically damped
        bend = std::clamp(bend + W * W * low * dt, -.001, .001);
        ppm.store(bend * 1e6, std::memory_order_relaxed);
        const double step = base * (1 + bend + std::clamp(2 * W * low, -.001, .001));
        const dsp::SincBank& B = dsp::sincBank(); constexpr int T = dsp::SincBank::TAPS, Z = dsp::SincBank::ZC;
        const int band = base < 1.01 ? 0 : dsp::SincBank::band(base);
        const int64_t have = f.end.load(std::memory_order_acquire); const float g = gain.load(std::memory_order_relaxed); bool gap = false;
        for (int i = 0; i < n; i++, pos += step) {
            const double fl = std::floor(pos); const int64_t k = (int64_t)fl - (Z - 1);
            if (k < 0 || k + T > have || k + Feed::SIZE - 8192 < have) { L[i] = R[i] = 0; fade = 0; gap = gap || k >= 0; continue; }
            const double ph = (pos - fl) * dsp::SincBank::PH; const int p = (int)ph; const float u = (float)(ph - p);
            const float* a = &B.t[((size_t)band * (dsp::SincBank::PH + 1) + (size_t)p) * T]; const float* b = p < dsp::SincBank::PH ? a + T : a;
            float x = 0, y = 0, hs[T];
            for (int j = 0; j < T; j++) { const float h = a[j] + (b[j] - a[j]) * u; hs[j] = h; x += h * f.left(k + j); y += h * f.right(k + j); }
            if (fade < 1) fade = std::min(1.0, fade + 50 / rate);   // 20 ms
            now_ += ((heard((int64_t)fl) ? g : 0.f) - now_) * (float)std::min(1.0, 700 / rate);
            L[i] = x * now_ * (float)fade; R[i] = y * now_ * (float)fade; if (where) where[i] = (int64_t)fl;
            for (int c = 0; c < nx; c++) { float z = 0; for (int j = 0; j < T; j++) z += hs[j] * f.extra(c, k + j); X[c][i] = z * now_ * (float)fade; }
        }
        if (gap) gaps.fetch_add(1, std::memory_order_relaxed);
    }
private:
    void rest(float* L, float* R, int n) { std::memset(L, 0, sizeof(float) * (size_t)n); std::memset(R, 0, sizeof(float) * (size_t)n); if (state.load(std::memory_order_relaxed) != waiting) state.store(waiting, std::memory_order_relaxed); }
    double pos = 0, sum = 0, held = 0, low = 0, bend = 0, fade = 0, wasRate = 0, ownRate = 0, lagNow = 0; int seen = 0; float now_ = 0;   // the card's thread only
};

// ---- when does each card arrive: a chirp from each in turn, one recording of all. The first card plays again at the end, which says
// how much the microphone's own crystal differs.
constexpr double kChirp = 1.0, kSlot = 2.0;                        // seconds; what is left of a slot is for echoes and late cards
inline std::vector<float> chirp(double rate, double level) {
    const int n = (int)(kChirp * rate); std::vector<float> s((size_t)n); const double a = 60, b = std::min(12000.0, rate * .4), k = std::log(b / a), PI = 3.141592653589793;
    for (int i = 0; i < n; i++) {
        const double t = i / rate, in = std::min(1.0, t / .02), out = std::min(1.0, (kChirp - t) / .01);
        s[(size_t)i] = (float)(level * std::sin(2 * PI * a * kChirp / k * (std::exp(t / kChirp * k) - 1)) * std::min(in, out));
    }
    return s;
}

}  // namespace follow
}  // namespace al
