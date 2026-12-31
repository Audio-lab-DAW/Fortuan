// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Rack's split (30 Dec 2026): in place of hearing the whole sound, each chain hears one part of it. The parts add up to the sound again,
// so a Rack whose chains are empty changes nothing you hear.
//
//   two, three   lows and highs, or lows, middle and highs: Linkwitz-Riley crossovers, 24 dB per octave, that may be moved while they
//                sound. The parts add up flat, turned in phase around the crossovers. No delay.
//   ms           what both sides share, and what tells them apart. Adds up to the sample.
//   lr           the left side and the right side. Adds up to the sample.
//   hits         the start of every hit, and what rings on after it. A gate that opens within a millisecond and falls over `len`; the
//                sound waits 2 ms for it, so the first edge of a hit belongs to the hit. Adds up to the sample.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "delay_ring.h"

namespace al {
namespace rack {

struct Split {
    enum Mode { Whole, Two, Three, MS, LR, Hits };
    static Mode of(const std::string& s) { return s == "two" ? Two : s == "three" ? Three : s == "ms" ? MS : s == "lr" ? LR : s == "hits" ? Hits : Whole; }
    static int parts(Mode m) { return m == Whole ? 1 : m == Three ? 3 : 2; }
    // which part a chain hears that does not say: they take the parts in turn. "all": the whole sound (-1)
    static int partOf(const std::string& to, size_t chain, int parts) {
        if (to == "all") return -1;
        if (to.size() == 1 && to[0] >= '1' && to[0] < '1' + parts) return to[0] - '1';
        return (int)(chain % (size_t)std::max(1, parts));
    }

    Mode mode = Whole;
    int n = 1;                       // the parts
    std::vector<float> L[3], R[3];   // one block of each
    double sr = 48000;

    // one second-order step of the crossover in the trapezoid form: low and high at once
    struct Half {
        double p = 0, q = 0;
        inline void run(double x, double a1, double a2, double a3, double& lo, double& hi) {
            const double v3 = x - q, v1 = a1 * p + a2 * v3; lo = q + a2 * p + a3 * v3; hi = x - kK * v1 - lo;
            p = 2 * v1 - p; q = 2 * lo - q;
        }
        void calm() { if (std::fabs(p) < 1e-25) p = 0; if (std::fabs(q) < 1e-25) q = 0; }
    };
    static constexpr double kK = 1.4142135623730951;
    struct Cross {   // both sides of a 4th-order crossover: lo + hi is the sound, turned in phase
        double a1 = 0, a2 = 0, a3 = 0, f = 0;
        Half one[2], low[2], high[2];
        void at(double hz, double sr) { if (hz == f) return; f = hz; const double g = std::tan(M_PI * std::min(hz / sr, .47)); a1 = 1 / (1 + g * (g + kK)); a2 = g * a1; a3 = g * a2; }
        inline void run(int c, double x, double& lo, double& hi) { double l, h, d; one[c].run(x, a1, a2, a3, l, h); low[c].run(l, a1, a2, a3, lo, d); high[c].run(h, a1, a2, a3, d, hi); }
        void calm() { for (int c = 0; c < 2; c++) { one[c].calm(); low[c].calm(); high[c].calm(); } }
    } x1, x2, turn;                  // turn: the lows take the upper crossover's phase as well, else the three would not add up
    double w1 = 200, w2 = 2500, f1 = 200, f2 = 2500;   // wanted and now

    // hits
    DelayRing wait; int late = 0;
    double sens = 50, len = 80, fast = 0, slow = 0, gate = 0, held = 0; bool open = false, ready = true;
    double cFall = 0, cUp = 0, cDown = 0, step = 0;

    void make(Mode m, double rate, int block) {
        mode = m; n = parts(m); sr = rate;
        for (int k = 0; k < 3; k++) { const size_t z = m != Whole && k < n ? (size_t)block : 0; L[k].assign(z, 0.f); R[k].assign(z, 0.f); }
        x1 = x2 = turn = Cross(); f1 = w1; f2 = w2;
        late = m == Hits ? (int)std::lround(.002 * sr) : 0; wait.make(late); wait.start(late);
        fast = slow = gate = held = 0; open = false; ready = true;
        cFall = std::exp(-1 / (.03 * sr)); cUp = 1 - std::exp(-1 / (.03 * sr)); cDown = 1 - std::exp(-1 / (.06 * sr)); step = 1 / (.001 * sr);
    }
    void want(double a, double b, double s, double ms) {
        w1 = std::min(16000., std::max(30., a)); w2 = std::min(18000., std::max(w1 * 1.25, b));
        sens = std::min(100., std::max(0., s)); len = std::min(400., std::max(10., ms));
    }
    // how far the gate is open, 0..1, soft at both ends
    static double soft(double g) { return g * g * (3 - 2 * g); }

    void run(const float* l, const float* r, int m) {
        if (mode == Two || mode == Three) {
            for (int i = 0; i < m;) {
                const int e = std::min(m, i + 32);   // the crossovers glide in steps of 32 frames
                const double c = 1 - std::exp(-32 / (.02 * sr));
                f1 = std::fabs(f1 - w1) < .01 * w1 * .01 ? w1 : f1 * std::pow(w1 / f1, c); f2 = std::fabs(f2 - w2) < .01 * w2 * .01 ? w2 : f2 * std::pow(w2 / f2, c);
                x1.at(f1, sr); if (mode == Three) { x2.at(f2, sr); turn.at(f2, sr); }
                for (; i < e; i++)
                    for (int s = 0; s < 2; s++) {
                        double lo, hi; x1.run(s, s ? r[i] : l[i], lo, hi);
                        std::vector<float>* o = s ? R : L;
                        if (mode == Two) { o[0][(size_t)i] = (float)lo; o[1][(size_t)i] = (float)hi; continue; }
                        double a, b, mid, top; turn.run(s, lo, a, b); x2.run(s, hi, mid, top);
                        o[0][(size_t)i] = (float)(a + b); o[1][(size_t)i] = (float)mid; o[2][(size_t)i] = (float)top;
                    }
            }
            x1.calm(); x2.calm(); turn.calm();
        } else if (mode == MS) {
            for (int i = 0; i < m; i++) { const float a = (l[i] + r[i]) * .5f; L[0][(size_t)i] = R[0][(size_t)i] = a; L[1][(size_t)i] = l[i] - a; R[1][(size_t)i] = r[i] - a; }
        } else if (mode == LR) {
            for (int i = 0; i < m; i++) { L[0][(size_t)i] = l[i]; R[0][(size_t)i] = 0; L[1][(size_t)i] = 0; R[1][(size_t)i] = r[i]; }
        } else if (mode == Hits) {
            // how much louder than what came before a hit has to be: 3 dB at the most sensitive, 15 dB at the least
            const double over = std::pow(10., (15 - .12 * sens) / 20), under = 1 + (over - 1) * .4;
            const double stay = len * .35 * .001 * sr, fall = 1 / (len * .65 * .001 * sr);
            for (int i = 0; i < m; i++) { L[0][(size_t)i] = l[i]; R[0][(size_t)i] = r[i]; }
            wait.run(L[0].data(), R[0].data(), m, late, 64);
            for (int i = 0; i < m; i++) {
                const double e = std::max(std::fabs((double)l[i]), std::fabs((double)r[i]));
                fast = std::max(e, fast * cFall); slow += (fast - slow) * (fast > slow ? cUp : cDown);
                const double base = slow + 3e-4;   // -70 dB: noise in a pause is no hit
                if (ready && fast > base * over) { open = true; ready = false; held = stay; }
                else if (!ready && fast < base * under) ready = true;
                if (open) { gate = std::min(1., gate + step); if (gate >= 1 && (held -= 1) <= 0) open = false; }
                else gate = std::max(0., gate - fall);
                const float g = (float)soft(gate), a = L[0][(size_t)i], b = R[0][(size_t)i];
                L[0][(size_t)i] = a * g; R[0][(size_t)i] = b * g; L[1][(size_t)i] = a - L[0][(size_t)i]; R[1][(size_t)i] = b - R[0][(size_t)i];
            }
            if (fast < 1e-15) fast = 0;
            if (slow < 1e-15) slow = 0;
        }
    }
};

}  // namespace rack
}  // namespace al
