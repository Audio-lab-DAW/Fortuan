// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Sound with Ableton Link (Link Audio): the mix and copies of up to four tracks go to whoever listens on this network, and up to four
// stereo channels of others come in as an input (uid "link"), so that tracks monitor and record them like any sound card's.
// 16 bit, not compressed; every buffer says at which beat its first sample is heard (engine/thalamus/link.cpp has the network's half).
//
// In time: a sound cannot be here at the moment it is heard over there. So the song itself waits (Sync::behindMs): all of Fortuan is
// heard that much behind the session, and a channel's sample for beat b meets the song's beat b in the speakers. Those who listen to
// Fortuan get its beats too and do the same, so everybody hears everything together. `behindMs` is as short as the network allows: the
// latest buffer of the last seconds, one block, what a listening track has in hand, and the output. It grows when a buffer comes too
// late, and gets shorter only while the song stands.
#pragma once
#include "np_link.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace al {
namespace link {

// One channel: written by the network's thread, read by the input's (neither is the device's thread).
struct NetFeed {
    static constexpr int64_t N = 1 << 18; static constexpr int TAPS = 16, HALF = 8, PH = 256;
    std::mutex m; std::vector<float> x = std::vector<float>((size_t)N * 2, 0.f), tab;
    int64_t w = 0; double sr = 0, t0 = 0, late = -1e9; int64_t at0 = 0; bool fed = false; uint64_t lost = 0, missed = 0;
    double tabFor = 0;
    struct Head { double pos = 0; bool runs = false; float gain = 0; } heads[2];   // 0: what tracks listen to, 1: what is recorded
    // n frames whose first one is heard at `us` of the session's clock; now: when they came
    void put(const int16_t* s, int ch, int n, double rate, double us, double now) {
        if (n < 1 || n > N / 4 || ch < 1 || !(rate > 0)) return;
        std::lock_guard<std::mutex> g(m);
        if (fed && rate == sr) {   // a buffer that never came leaves its place empty
            const double gap = (us - t0) * 1e-6 * sr - (double)(w - at0);
            if (gap > 16 && gap < sr) { const int64_t k = (int64_t)std::llround(gap); for (int64_t i = 0; i < k; i++) x[(size_t)((w + i) % N) * 2] = x[(size_t)((w + i) % N) * 2 + 1] = 0; w += k; lost++; }
        } else if (rate != sr) heads[0].runs = heads[1].runs = false;
        sr = rate; fed = true; at0 = w; t0 = us;
        for (int i = 0; i < n; i++) { float* d = &x[(size_t)((w + i) % N) * 2]; d[0] = s[i * ch] / 32768.f; d[1] = s[i * ch + (ch > 1 ? 1 : 0)] / 32768.f; }
        w += n; late = std::max(late, now - (us + n / rate * 1e6));
    }
    // the latest buffer since the last call, in microseconds after its end was heard
    double takeLate() { std::lock_guard<std::mutex> g(m); const double l = late; late = -1e9; return l; }
    void table(double r) {   // a windowed sinc; r = the channel's rate / ours
        if (tabFor == r) return;
        tabFor = r; tab.assign((size_t)(PH + 1) * TAPS, 0.f); const double fc = r > 1 ? 0.94 / r : 1, pi = 3.141592653589793;
        for (int p = 0; p <= PH; p++) {
            double sum = 0; float* t = &tab[(size_t)p * TAPS];
            for (int k = 0; k < TAPS; k++) {
                const double v = (k - (HALF - 1)) - (double)p / PH, win = std::fabs(v) >= HALF ? 0 : 0.42 + 0.5 * std::cos(pi * v / HALF) + 0.08 * std::cos(2 * pi * v / HALF);
                t[k] = (float)((v == 0 ? fc : std::sin(pi * fc * v) / (pi * v)) * win); sum += t[k];
            }
            for (int k = 0; k < TAPS; k++) t[k] = (float)(t[k] / sum);
        }
    }
    void one(double p, float& l, float& r) const {
        const int64_t i = (int64_t)std::floor(p); const double fr = (p - (double)i) * PH; const int k = (int)fr; const float a = (float)(fr - k);
        const float *u = &tab[(size_t)k * TAPS], *v = u + TAPS; l = r = 0;
        for (int q = 0; q < TAPS; q++) { const float c = u[q] + a * (v[q] - u[q]), *f = &x[(size_t)((i + q - (HALF - 1) + N) % N) * 2]; l += c * f[0]; r += c * f[1]; }
    }
    // n frames at `rate`; the first one is to be heard at `us`. false: nothing came for this time, silence
    bool read(int head, float* L, float* R, int n, double rate, double us) {
        double& pos = heads[head].pos; bool& runs = heads[head].runs; float& gain = heads[head].gain;
        std::lock_guard<std::mutex> g(m); std::fill(L, L + n, 0.f); std::fill(R, R + n, 0.f);
        if (!fed) return false;
        const double r = sr / rate, want = (double)at0 + (us - t0) * 1e-6 * sr; table(r);
        double step = r;
        if (!runs || std::fabs(want - pos) > 0.004 * sr) { if (!(runs && gain > 0)) pos = want; else gain = -1; }   // somewhere else: out first, in there
        else step = r * (1 + std::max(-0.003, std::min(0.003, (want - pos) / (0.25 * sr))));
        const bool have = pos - HALF >= (double)(w - N) && pos >= HALF && pos + n * step + HALF < (double)w;
        if (!have) { if (runs) missed++; runs = false; gain = 0; pos = want; return false; }
        const bool out = gain < 0; const float from = out ? 1.f : gain, to = out ? 0.f : 1.f; const int f = std::min(n, 128);
        for (int i = 0; i < n; i++) { one(pos, L[i], R[i]); pos += step; const float k = i < f ? from + (to - from) * (float)(i + 1) / f : to; L[i] *= k; R[i] *= k; }
        gain = to; runs = !out; return true;
    }
    void clear() { std::lock_guard<std::mutex> g(m); fed = false; heads[0] = heads[1] = Head(); w = at0 = 0; late = -1e9; }
};

// The input "link": eight channels, a pair for each of the four feeds. Each block is read twice: `live` is what the listening tracks play
// after their stock and the output (so it is ahead of the song), and what the callback gets is what is heard at that very moment. A take
// is placed by the second one: it does not move when the stock does, as when Play starts.
struct NetIn {
    static constexpr int FEEDS = 4, CH = 2 * FEEDS, BLOCK = 256;
    using Fn = void (*)(void*, const float* const*, int, int);
    static NetFeed& feed(int k) { static NetFeed f[FEEDS]; return f[k]; }
    static std::atomic<uint32_t>& used() { static std::atomic<uint32_t> u{0}; return u; }   // bit k: feed k has a channel
    ~NetIn() { stop(); }
    bool on() const { return run.load(std::memory_order_relaxed); }
    double rate() const { return sr; }
    double lateFrames() const { return late.load(std::memory_order_relaxed) * sr; }   // the callback's block: how long ago its first sample was heard
    const float* const* live() const { return lp; }                                 // only inside the callback
    bool ready() const { return settled.load(std::memory_order_relaxed); }           // how long the song waits is known: a take can start
    double behindMs() const { return wait.load() * 1e3; }
    bool start(Sync* sync, double rate_, std::function<double()> ahead_, std::function<bool()> takes, Fn fn, std::string& err) {
        stop();
        if (!sync->on.load() || !sync->session.load()) { err = "Ableton Link is disabled"; return false; }
        sr = rate_; run = true; settled = false; late = 0; wait = 0;
        th = std::thread([this, sync, ahead_, takes, fn] { loop(*sync, ahead_, takes, fn); });
        return true;
    }
    void stop() { run = false; if (th.joinable()) th.join(); }

private:
    std::thread th; std::atomic<bool> run{false}; double sr = 48000; std::atomic<double> late{0}, wait{0}; std::atomic<bool> settled{false}; const float* lp[CH] = {};
    void loop(Sync& S, const std::function<double()>& aheadNow, const std::function<bool()>& takes, Fn fn) {
        std::vector<float> x((size_t)BLOCK * CH * 2, 0.f); const float* p[CH]; for (int c = 0; c < CH; c++) lp[c] = &x[(size_t)c * BLOCK], p[c] = lp[c] + (size_t)BLOCK * CH;
        Session* s = S.session.load(); const double us = BLOCK / sr * 1e6; double next = (double)s->now(), a = std::max(0.0, aheadNow()), lateMost = 0, lateWas = 0; int warm = 0, looks = 0, known = 0, lateAt = -100000; double pace = 0, hold = 0;
        while (run.load()) {
            const double now = (double)s->now();
            if (now < next) { std::this_thread::sleep_for(std::chrono::microseconds((int64_t)std::min(next - now, 5000.0) + 1)); continue; }
            if (now - next > 200000) { next = now; warm = 0; }          // the computer slept
            const double seen = aheadNow();                             // from this block's first sample to the speakers
            if (seen < 0) {}
            else if (warm < 200 || std::fabs(seen - a) > 0.03) { warm = std::fabs(seen - a) > 0.03 && warm >= 200 ? 0 : warm + 1; a += (seen - a) / std::min(warm + 1, 100); hold = a; }
            else a += (seen - a) / 400;
            pace = std::max(-3e-4, std::min(3e-4, (a - hold) * 0.05));  // the listening tracks' stock neither grows nor runs out: two clocks
            // how long the song waits
            double came = -1e9; const uint32_t on = used().load();
            if (looks++ % 40 == 0) {
                for (int k = 0; k < FEEDS; k++) if (on >> k & 1) came = std::max(came, feed(k).takeLate());
                if (came > -1e8) {                          // one late buffer in 10 seconds is let go: a short gap, and the song does not move for it
                    if (known < 5) lateMost = known++ ? std::max(lateMost, came) : came;
                    else if (came > lateMost) { if (looks - lateAt < 2000) lateMost = std::min(came, lateWas), lateWas = came; else lateWas = came; lateAt = looks; }
                    else lateMost = std::max(came, lateMost - 200);   // a quiet network: 1 ms a second shorter
                }
                // while a take runs the song stays where it is
                const double need = on ? std::max(0.0, lateMost * 1e-6) + a + (BLOCK + 2 * NetFeed::HALF) / sr + 0.004 : 0, w0 = wait.load();
                if ((came > -1e8 || !on) && !takes()) if (need > w0 || (need < w0 - 0.015 && !S.plays.load())) wait.store(on ? std::min(0.5, std::ceil(need * 100 + 0.5) / 100) : 0);
                settled = !on || known > 1 || looks > 400;   // (a channel that sends nothing keeps no take waiting)
                S.behindMs.store(wait.load() * 1e3);
            }
            const double heard = next - wait.load() * 1e6;              // where the song is heard now
            for (int k = 0; k < FEEDS; k++) for (int h = 0; h < 2; h++) {
                float *L = &x[(size_t)(2 * k + h * CH) * BLOCK], *R = L + BLOCK;
                if (on >> k & 1) feed(k).read(h, L, R, BLOCK, sr, h ? heard : heard + a * 1e6); else { std::fill(L, L + BLOCK, 0.f); std::fill(R, R + BLOCK, 0.f); }
            }
            late.store(((double)s->now() - next) * 1e-6, std::memory_order_relaxed);
            fn(nullptr, p, CH, BLOCK);
            next += us * (1 + pace);
        }
        S.behindMs = 0;
    }
};

}  // namespace link
}  // namespace al
