// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Distort's Crush and Echo (30 Dec 2026). All of it rests at 0, and then Distort is what it was, sample for sample.
//
//   Note crush  the sound is held in steps at a whole multiple of a note's frequency, so what the steps add is in tune with that note.
//   Grit        fewer levels, spaced as a telephone line spaces them (mu-law): quiet sounds stay clear longer than loud ones.
//   Shadow      a sine on the pitch heard, snapped to the nearest semitone, as loud as the sound.
//   Echo        in note values. Bend sends the echo back into the curve, where it bends what is played now. The way round is
//               limited twice (a soft ceiling and a gain that only turns down), so it can ring on but never run away.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace al {
namespace heat {

inline double noteBeats(const std::string& s) {
    return s == "1/16" ? .25 : s == "1/8T" ? 1.0 / 3 : s == "1/8" ? .5 : s == "1/4" ? 1 : s == "1/2" ? 2 : s == "1/16d" ? .375 : .75;   // 1/8 dotted
}
inline int noteOf(const std::string& s) {
    static const char* const k[12] = {"c", "cs", "d", "ds", "e", "f", "fs", "g", "gs", "a", "as", "b"};
    for (int i = 0; i < 12; i++) if (s == k[i]) return i;
    return 0;
}

struct Crush {
    double sr = 48000, crush = 0, grit = 0, shadow = 0, echo = 0, bend = 0, fb = 0, step = 1, frames = 12000;
    double c = 0, g = 0, sh = 0, ec = 0, bd = 0, f = 0, now = 12000;                 // where they stand now (smoothed)
    double ph = 0, hold[2] = {0, 0}, last[2] = {0, 0}, lp = 0, env = 0, hz = 0, sph = 0, lim = 1, tl[2] = {0, 0}, dcx[2] = {0, 0}, dcy[2] = {0, 0};
    int since = 0; bool up = false; std::vector<float> mem[2]; int w = 0;
    void make(double rate) { sr = rate; const size_t n = (size_t)(4.2 * rate); for (auto& m : mem) m.assign(n, 0.f); }
    bool pre() const { return crush > 0 || grit > 0 || shadow > 0 || c > 1e-4 || g > 1e-4 || sh > 1e-4; }
    bool loop() const { return echo > 0 || bend > 0 || ec > 1e-4 || bd > 1e-4; }
    void to(double cr, double gr, double sw, double e, double b, double feed, int note, double secs) {
        crush = cr; grit = gr; shadow = sw; echo = e; bend = b; fb = feed;
        const double hzN = 130.8127826502993 * std::exp2(note / 12.0);
        step = std::min(1.0, hzN * std::max(2.0, std::round(std::exp2(6.5 - 5 * cr))) / sr);
        frames = std::min(std::max(32.0, secs * sr), (double)mem[0].size() - 4);
    }
    void glide() { const double k = .002; c += (crush - c) * k; g += (grit - g) * k; sh += (shadow - sh) * k; ec += (echo - ec) * k; bd += (bend - bd) * k; f += (fb - f) * k; now += (frames - now) * .0004; }
    // what goes into the curve
    void before(double* x) {
        const double m = .5 * (x[0] + x[1]), a = std::fabs(m);
        env += (a - env) * (a > env ? .005 : .0008);
        if (sh > 1e-4) {
            lp += (m - lp) * std::min(1.0, 2 * M_PI * 600 / sr); ++since;
            if (!up && lp > env * .12) { up = true; const double p = sr / std::max(1, since); since = 0;
                if (p > 35 && p < 1000) { const double want = 440 * std::exp2(std::round(12 * std::log2(p / 440)) / 12.0); hz = hz > 0 ? hz + (want - hz) * .5 : want; } }
            else if (up && lp < -env * .12) up = false;
            sph += hz / sr; sph -= std::floor(sph);
        }
        if (crush > 0 || c > 1e-4) {
            ph += step;
            if (ph >= 1) { ph -= 1; const double t = step > 0 ? std::min(1.0, ph / step) : 0; for (int k = 0; k < 2; k++) hold[k] = x[k] + (last[k] - x[k]) * t; }
        }
        for (int k = 0; k < 2; k++) {
            last[k] = x[k];
            double y = x[k] + (hold[k] - x[k]) * std::min(1.0, c * 6);
            if (g > 1e-4) {
                const double mu = 255, n = std::exp2(9 - 7.5 * g), u = std::max(-2.0, std::min(2.0, y)), s = u < 0 ? -1 : 1;
                const double q = std::round(std::log1p(mu * std::fabs(u)) / std::log1p(mu) * n) / n, back = s * std::expm1(q * std::log1p(mu)) / mu;
                y += (back - y) * std::min(1.0, g * 8);
            }
            x[k] = y + sh * env * 1.3 * std::sin(2 * M_PI * sph);
        }
    }
    // the echo of last time round, for the curve (Bend) and for the ear (Echo)
    void tail(double* t) {
        const int n = (int)mem[0].size();
        double rp = w - now; while (rp < 0) rp += n;
        const int i = (int)rp; const double fr = rp - i;
        for (int k = 0; k < 2; k++) t[k] = mem[k][(size_t)(i % n)] * (1 - fr) + mem[k][(size_t)((i + 1) % n)] * fr;
    }
    // what comes out of the tone goes round
    void after(const double* wet, const double* t) {
        double in[2], pk = 0;
        for (int k = 0; k < 2; k++) {
            tl[k] += (t[k] - tl[k]) * std::min(1.0, 2 * M_PI * 5200 / sr);
            const double v = wet[k] + tl[k] * f * .95 * (1 - .6 * bd);   /* Bend takes its own way round */ const double y = v - dcx[k] + .9985 * dcy[k]; dcx[k] = v; dcy[k] = std::fabs(y) < 1e-30 ? 0 : y;
            in[k] = std::tanh(dcy[k]); pk = std::max(pk, std::fabs(in[k]));
        }
        const double want = pk > .7 ? .7 / pk : 1; lim += (want - lim) * (want < lim ? .02 : .00005);
        for (int k = 0; k < 2; k++) mem[k][(size_t)w] = (float)(in[k] * lim);
        if (++w >= (int)mem[0].size()) w = 0;
    }
    void clear() { for (auto& m : mem) std::fill(m.begin(), m.end(), 0.f); hold[0] = hold[1] = last[0] = last[1] = lp = env = hz = 0; tl[0] = tl[1] = dcx[0] = dcx[1] = dcy[0] = dcy[1] = 0; lim = 1; }
};

}  // namespace heat
}  // namespace al
