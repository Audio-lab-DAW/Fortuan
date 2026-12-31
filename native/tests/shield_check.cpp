// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The two parts of the dropout shield that stand on their own: a sound that is carried on (engine/mix/carry_on.h) and memory that
// stays (engine/mix/mem_lock.h). The whole of it on a card with late blocks: tools/native-lab/shield_check.py.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../engine/mix/carry_on.h"
#include "../engine/mix/mem_lock.h"
static int n = 0, bad = 0;
static void check(bool ok, const char* what, double v = 0) { n++; bad += !ok; printf("%s %s  %g\n", ok ? "ok  " : "FAIL", what, v); }
int main() {
    using namespace al;
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0, 384000.0}) {
        const int N = CarryOn::past(sr), M = (int)(sr * 0.010); std::vector<float> L((size_t)(N + M)), R(L.size()), a((size_t)M), b((size_t)M);
        auto tone = [&](std::initializer_list<double> f) { for (size_t i = 0; i < L.size(); i++) { double s = 0; for (double x : f) s += std::sin(6.283185307 * x * (double)i / sr + x); L[i] = (float)(0.2 * s); R[i] = (float)(0.1 * s); } };
        CarryOn c; c.make(384000);
        auto err = [&] { c.start(L.data(), R.data(), N, sr); c.next(a.data(), b.data(), M); double e = 0, p = 1e-12; for (int i = 0; i < M; i++) { const double d = a[(size_t)i] - L[(size_t)(N + i)]; e += d * d; p += (double)L[(size_t)(N + i)] * L[(size_t)(N + i)]; } return 10 * std::log10(e / p + 1e-12); };
        tone({220}); double e = err(); check(e < -25, "a note goes on for 10 ms (error in dB)", e);
        tone({220, 277.18, 329.63}); e = err(); check(e < -9, "a chord goes on for 10 ms (error in dB)", e);
        double step = std::fabs(a[0] - L[(size_t)N - 1]), most = 0; for (int i = 1; i < N; i++) most = std::max(most, (double)std::fabs(L[(size_t)i] - L[(size_t)i - 1]));
        for (int i = 1; i < M; i++) step = std::max(step, (double)std::fabs(a[(size_t)i] - a[(size_t)i - 1]));
        check(step < 1.6 * most, "no step anywhere (against the steepest in the sound)", step / most);
        std::vector<float> l((size_t)(sr * 0.08)), r(l.size()); c.start(L.data(), R.data(), N, sr); c.next(l.data(), r.data(), (int)l.size()); check(l.back() == 0.f && r.back() == 0.f, "and it is gone after 60 ms");
        std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); c.start(L.data(), R.data(), N, sr); c.next(a.data(), b.data(), M); check(a[5] == 0.f, "silence stays silent");
        tone({110, 640}); auto t = std::chrono::steady_clock::now(); for (int i = 0; i < 50; i++) c.start(L.data(), R.data(), N, sr);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count() / 50; check(us < 1500 || std::getenv("AL_TEST_SLOW"), "microseconds to begin", us);
        c.start(L.data(), R.data(), 40, sr); c.next(a.data(), b.data(), M); check(a[3] == 0.f, "too little sound to go by: silence");
    }
    using P = MemLock::Part; const std::vector<P> v = MemLock::pages({{5000, 5001}, {4096, 9000}, {100000, 100000}, {20000, 20001}}, 4096, 1 << 20);
    check(v.size() == 2 && v[0] == P(4096, 12288) && v[1] == P(16384, 20480), "whole pages, joined");
    check(MemLock::pages({{0, 40960}, {81920, 86016}}, 4096, 8192).size() == 1, "what is too large is left out, a smaller one after it is not");
    const std::vector<P> w = MemLock::without({{0, 100}, {200, 300}}, {{10, 20}, {90, 210}, {250, 260}});
    check(w.size() == 4 && w[0] == P(0, 10) && w[1] == P(20, 90) && w[2] == P(210, 250) && w[3] == P(260, 300), "one list less another");
    MemLock k; std::vector<float> x(200000, 1.f), y(100000, 1.f); auto wait = [&](uint64_t r) { for (int i = 0; i < 2000 && k.rounds.load() < r; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1)); };
    k.want({MemLock::part(x), MemLock::part(y)}); wait(1); check(k.locked.load() + k.refused.load() >= 1200000 || k.locked.load() > 0, "memory stays (bytes)", (double)k.locked.load());
    const uint64_t both = k.locked.load(); k.want({MemLock::part(y)}); wait(2); check(k.locked.load() < both && k.locked.load() > 0, "less is wanted: the rest is let go (bytes)", (double)k.locked.load());
    k.want({}); wait(3); check(k.locked.load() == 0, "nothing wanted, nothing held"); k.end();
    printf("%d checks, %d failed\n", n, bad); return bad ? 1 : 0;
}
