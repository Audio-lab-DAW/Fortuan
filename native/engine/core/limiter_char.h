// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Master Limiter's characters (`alg` velvet, glass, ember, flint; dev_limiter.h, 28 Dec 2026): one engine, each character its own
// set of amounts behind four dials. The sound is taken apart into BODY (what lasts) and SNAP (what is fast and new), so that both add
// up to the sound itself (to -180 dB) when nothing is done:
//   1 Ranges   four ranges (under 200 Hz, to 1 kHz, to 4.5 kHz, above) through filters that turn no phase (boxes in a row, 2.3 ms
//              late); each range is the difference of two of them, so the four add up to the sound
//   2 Snap     in the three upper ranges: what is louder than everything in the 30 ms before it is new. It counts by how much
//              louder, never by how loud, so a soft click is a snap as well; a steady tone, a chord that beats and a hiss are
//              none. A snap lasts 5 to 10 ms, the lower the longer, and its share (0..1) comes and goes smoothly, a moment before
//              the snap arrives. The low range is body always: bass is never cut short
//   3 Body     each range of the body is levelled slowly against the ceiling (pressed above its line, lifted a little below),
//              the ranges tied together more or less; low-order overtones for the two low ranges of the body alone (Warmth);
//              where the body stands close to the ceiling it gives way under a snap for a moment (not the low range)
//   4 Snap     louder or softer, range by range; then both together again
// Behind it stand our four stages (limiter_core.h), 3.5 ms ahead, with the style the character names: they take what is still over.
// Left and right always move together: the picture stays. Quick (for playing live): ranges through simple filters, 0.1 ms late.
// Everything is allocated when it is made. Numbers it is steered by may change with every block.
#pragma once
#include <cstring>
#include "limiter_core.h"

namespace al {
namespace mlim {

// the amounts the engine works with: one character with its dials set
struct Tone {
    double slope = 0, thr[4] = {-6, -9, -12, -15}, sw[4] = {1, 1, 1, 1};   // Body: how much of what stands over its line goes (0..1), the lines (dB under the ceiling)
    double up = 0, uw[4] = {1, 1, 1, 1};                                    // how far the body is lifted below its line, dB
    double lift = 0, lw[4] = {1, 1, 1, 1};                                  // Snap: louder or softer, dB
    double keep = 0, room = 0;                                              // how far the body gives way under a snap: close to the ceiling, and anywhere, dB
    double tie = .5;                                                        // how much the ranges move together, 0..1
    double att = 25, rel = 180;                                             // how fast the body's level is followed, ms
    double h2 = 0, h3 = 0;                                                  // Warmth: second and third overtone
    double len = 1;                                                         // how long a snap lasts, 1 = 5 to 10 ms
    double sty = 1, tips = 2, peaks = .5;                                   // the limiter behind it: 0 Clean, 1 Punch, 2 Loud; how far over the ceiling Level leaves what is short, and how much of that is for Peaks, dB
};
// a character: what each dial means at 0, 50 and 100, and what stays
struct Kind {
    const char* id; double smooth[3], snap[3], warm[3], body[3];
    double thr[4], sw[4], uw[4], lw[4], keep, room, tie, att, rel, e2, e3, len, sty, tips, peaks;
    static double at(const double* v, double d) { d = std::max(0., std::min(100., d)) / 50; return d < 1 ? v[0] + (v[1] - v[0]) * d : v[1] + (v[2] - v[1]) * (d - 1); }
    // release: a quarter to four times, as Set::rel
    Tone tone(double smo, double snp, double wrm, double bdy, double release) const {
        Tone t; t.slope = at(smooth, smo); t.lift = at(snap, snp); t.up = at(body, bdy); const double w = at(warm, wrm), f = std::max(0., std::min(100., snp)) / 50;
        for (int k = 0; k < 4; k++) { t.thr[k] = thr[k]; t.sw[k] = sw[k]; t.uw[k] = uw[k]; t.lw[k] = lw[k]; }
        t.keep = keep * std::min(f, 1.5); t.room = room * f; t.tie = tie; t.att = att; t.rel = rel * release;
        t.h2 = .06 * w * e2; t.h3 = .1 * w * e3; t.len = len; t.sty = sty; t.tips = tips; t.peaks = peaks; return t;
    }
};
constexpr int kKinds = 4;
// velvet  smooth and full, and the snaps stay sharp: the body is evened and lifted in every range, a little warmth, the snaps pass a hair louder
// glass   open and pure: all ranges move as one, nothing is added, the snaps pass as they are
// ember   warm and thick: the body pressed and lifted most, with overtones; the snaps a hair softer
// flint   dry and hard: the body kept short, the snaps louder and longer, and the body gives way to them most
inline const Kind& kind(int k) {
    static const Kind K[kKinds] = {
        {"velvet", {0, .4, .7}, {-3, 2, 5}, {0, .5, 1.2}, {0, 2.5, 5}, {-6, -9, -12, -15}, {.8, 1, 1.2, 1.3}, {1, 1, .8, .6}, {1, .7, 1, 1.2}, 3, .5, .4, 25, 180, 1, .6, 1, 1, 4, 2},
        {"glass", {0, .1, .35}, {-2, 0, 3}, {0, 0, .5}, {0, .5, 2.5}, {-5, -8, -11, -14}, {1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}, 1.5, 0, 1, 40, 250, 1, .3, 1, 0, 2, 2},
        {"ember", {0, .5, .8}, {-4, -1, 2}, {0, 1.2, 2.2}, {0, 4, 6.5}, {-7, -10, -13, -16}, {1, 1, 1.1, 1.2}, {1, 1, .7, .4}, {1, 1, 1, 1}, 1.5, .3, .3, 30, 220, .7, 1.2, 1, .7, 2, 1},
        {"flint", {0, .15, .45}, {-2, 4, 7}, {0, .15, .8}, {-4, -2, 2}, {-5, -8, -11, -14}, {1, .8, .6, .5}, {1, 1, 1, 1}, {1, .8, 1, 1.2}, 4.5, 1.5, .5, 12, 90, .3, 1, 1.4, 1.4, 5, 1.5}};
    return K[k];
}
inline const char* kindId(int k) { return kind(k).id; }
// which character a name means; -1: none
inline int kindOf(const char* name) { for (int k = 0; k < kKinds; k++) if (!std::strcmp(name, kindId(k))) return k; return -1; }

struct Char {
    double sr; bool quick; int delay = 0;
    double sum[4] = {};   // body before and after, snap before and after (squares, since they were last read)
    float share = 0;      // the largest share of snap since it was last read, 0..1
    explicit Char(double rate, bool q) : sr(rate), quick(q) {
        auto fr = [&](double ms) { return std::max(1, (int)std::lround(ms * sr / 1000)); };
        static const double edge[3] = {200, 1000, 4500}, efW[4] = {1.5, 1, .5, .25}, laW[4] = {1.2, 1, .7, .5}, fall[4] = {6, 4, 2.5, 1.5};
        int D = 0;
        if (quick) D = fr(.08);
        else {
            // boxes in a row are near a bell: as wide as the edge asks, and an even number of half frames late
            for (int e = 0; e < 3; e++) {
                const double var = 3 * std::pow(.1325 * sr / edge[e], 2); const int base = std::max(1, (int)std::sqrt(1 + var)); int best = 0; double miss = 1e30;
                for (int j = 0; j <= 4; j += 2) { const double v = (4 - j) * (base * base - 1.) + j * ((base + 1.) * (base + 1) - 1), m = std::fabs(v - 4 * var); if (m < miss) { miss = m; best = j; } }
                for (int j = 0; j < 4; j++) len[e][j] = base + (j < best ? 1 : 0);
                late[e] = (len[e][0] + len[e][1] + len[e][2] + len[e][3] - 4) / 2;
            }
            D = late[0];
            for (int c = 0; c < 2; c++) for (int e = 0; e < 3; e++) { pad[c][e].init(D - late[e]); for (int j = 0; j < 4; j++) gz[c][e][j].init(len[e][j], 0); }
        }
        for (int c = 0; c < 2; c++) { xw[c].init(D); for (int e = 0; e < 3; e++) { dv[c][e].set(edge[2 - e], sr); k1[e] = 1 - std::exp(-2 * 3.14159265358979 * edge[e] / sr); } }
        for (int k = 0; k < 4; k++) {
            int ew = fr(efW[k]), la = fr(laW[k]);
            if (la + ew / 4 > D) { la = std::max(1, D * 2 / 3); ew = std::max(1, std::min(ew, (D - la) * 4)); }
            ef[k].init(ew, 0); lenS[k] = (double)fr(k <= 1 ? 10 : k == 2 ? 7 : 5); rw[k].init(fr(10 * 2.5)); rm[k].init(fr(30));
            wm[k].init(la + 1); wb[k].init(la, 0); wp[k].init(std::max(0, D - la - ew / 4)); wdec[k] = std::exp(-1000 / (fall[k] * sr));
        }
        delay = D; kg = tc(30); kdc = tc(4);
        for (int k = 0; k < 4; k++) gb[k] = gs[k] = tg[k] = ts[k] = 1;
    }
    // x is already as loud as it shall be pushed; C, the ceiling (linear), may move with every frame. y is what goes on to the limiter
    void run(const Tone& t, const float* const x[2], const float* ceil, float* const y[2], int n) {
        const double ka = tc(t.att), kr = tc(t.rel);
        const double s0 = 1.585, s1i = 1 / (6.31 - s0);   // a snap begins 2 dB over what was, and is one wholly at 8
        for (int k = 0; k < 4; k++) lag[k] = std::max(1, std::min((int)rw[k].r.size() - 1, (int)std::lround(lenS[k] * t.len)));
        double bi = 0, bo = 0, si = 0, so = 0;
        for (int i = 0; i < n; i++) {
            const double C = ceil[i];
            // 2 what is new in each range
            double E[4] = {};
            for (int c = 0; c < 2; c++) {
                Svf* f = dv[c]; f[0].push(x[c][i]); f[1].push(f[0].lp); f[2].push(f[1].lp);
                E[3] += f[0].hp * f[0].hp; E[2] += f[1].hp * f[1].hp; E[1] += f[2].hp * f[2].hp; E[0] += f[2].lp * f[2].lp;
            }
            double wmax = 0;
            eb[0] += (E[0] - eb[0]) * (E[0] > eb[0] ? ka : kr); gb[0] += (tg[0] - gb[0]) * kg;   // the low range is body, always: bass is never cut short
            for (int k = 1; k < 4; k++) {
                const float e = (float)ef[k].push(E[k]); rw[k].push(e);
                const float past = -rm[k].push(-ago(rw[k], lag[k]));
                const double u = std::max(0., std::min(1., (e / (past + 1e-9) - s0) * s1i)), raw = u * u * (3 - 2 * u);
                const double in = E[k] * (1 - raw); eb[k] += (in - eb[k]) * (in > eb[k] ? ka : kr);
                const double held = wp[k].push((float)wb[k].push(-wm[k].push((float)-raw))), old = w[k] * wdec[k];
                w[k] = held > old ? held : old < 1e-5 ? 0 : old;
                if (w[k] > wmax) wmax = w[k];
                gb[k] += (tg[k] - gb[k]) * kg; gs[k] += (ts[k] - gs[k]) * kg;
            }
            if (wmax > share) share = (float)wmax;
            if (!(cn++ & 15)) aim(t, C);
            h2 += (t.h2 - h2) * kg; h3 += (t.h3 - h3) * kg;
            // 1 and 3: the ranges, body and snap apart
            const double duck = 1 - dk * wmax;   // the body gives way
            for (int c = 0; c < 2; c++) {
                const double v = x[c][i], xd = xw[c].push((float)v); double g[3];
                if (quick) for (int e = 0; e < 3; e++) g[e] = l1[c][e] += k1[e] * (xd - l1[c][e]);
                else for (int e = 0; e < 3; e++) { double q = pad[c][e].push((float)v); for (int j = 0; j < 4; j++) q = gz[c][e][j].push(q); g[e] = q; }
                const double b[4] = {g[0], g[1] - g[0], g[2] - g[1], xd - g[2]};
                const double m0 = b[0] * (1 - w[0]), m1 = b[1] * (1 - w[1]), m2 = b[2] * (1 - w[2]), m3 = b[3] * (1 - w[3]);
                const double q0 = b[0] * w[0], q1 = b[1] * w[1], q2 = b[2] * w[2], q3 = b[3] * w[3], mi = m0 + m1 + m2 + m3, qi = q0 + q1 + q2 + q3;
                double lo = m0 * gb[0] + m1 * gb[1] * duck; const double hi = (m2 * gb[2] + m3 * gb[3]) * duck;
                if (h2 > 1e-6 || h3 > 1e-6) {   // Warmth: overtones of the low body alone, the second without what it adds under 40 Hz
                    const double u = lo / C, u2 = u * u, d = 1 / (1 + u2), ev = u2 * d; dc[c] += (ev - dc[c]) * kdc;
                    lo += C * (h2 * (ev - dc[c]) - h3 * u2 * u * d);
                }
                const double bq = lo + hi, sq = q0 * gs[0] + q1 * gs[1] + q2 * gs[2] + q3 * gs[3];
                y[c][i] = (float)(bq + sq); bi += mi * mi; si += qi * qi; bo += bq * bq; so += sq * sq;
            }
        }
        sum[0] += bi; sum[1] += bo; sum[2] += si; sum[3] += so;
    }
    // what has died away is nothing
    void tidy() {
        auto z = [](double& v) { if (std::fabs(v) < 1e-25) v = 0; };
        for (int c = 0; c < 2; c++) { for (auto& f : dv[c]) { z(f.s1); z(f.s2); } for (double& v : l1[c]) z(v); z(dc[c]); }
        for (double& v : eb) z(v);
    }

private:
    struct Svf {   // a low and a high pass in one, 12 dB an octave
        double g = 0, a = 0, s1 = 0, s2 = 0, lp = 0, hp = 0;
        void set(double f, double sr) { g = std::tan(3.14159265358979 * std::min(f, sr * .45) / sr); a = 1 / (1 + g * (g + 1.4142135623731)); }
        void push(double x) { hp = (x - (g + 1.4142135623731) * s1 - s2) * a; const double v1 = g * hp, bp = v1 + s1; s1 = bp + v1; const double v2 = g * bp; lp = v2 + s2; s2 = lp + v2; }
    };
    int len[3][4] = {}, late[3] = {}, lag[4] = {1, 1, 1, 1}; uint32_t cn = 0;
    double k1[3] = {}, l1[2][3] = {}, lenS[4] = {}, wdec[4] = {}, kg = 0, kdc = 0, dk = 0;
    Svf dv[2][3]; Box ef[4], wb[4], gz[2][3][4]; Wait rw[4], wp[4], xw[2], pad[2][3]; SlideMin rm[4], wm[4];
    double eb[4] = {}, w[4] = {}, gb[4], gs[4], tg[4], ts[4], h2 = 0, h3 = 0, dc[2] = {};

    double tc(double ms) const { return 1 - std::exp(-1000 / (ms * sr)); }
    static float ago(const Wait& q, int d) { const int n = (int)q.r.size(); int at = q.p - 1 - d; if (at < 0) at += n; if (at < 0) at += n; return q.r[(size_t)at]; }
    // where each range of the body shall stand: pressed above its line, lifted below it, and no lift for what is nearly silent
    void aim(const Tone& t, double C) {
        double g[4], mean = 0, all = 0;
        for (int k = 0; k < 4; k++) {
            const double L = 4.342944819 * std::log(eb[k] / (2 * C * C) + 1e-12) + 3, x = L - t.thr[k], over = x < -3 ? 0 : x > 3 ? std::min(x, 9.) : (x + 3) * (x + 3) / 12;   // at most 9 dB over count: pushed further, the limiter behind takes it all
            g[k] = -t.slope * t.sw[k] * over + t.up * t.uw[k] * std::max(0., std::min(1., -x / 10)) * std::max(0., std::min(1., (34 + x) / 14)); mean += g[k] / 4; all += eb[k];
        }
        // how close the whole body stands to the ceiling: from 12 dB under it the body begins to give way under a snap, wholly from 3
        const double hot = std::max(0., std::min(1., (4.342944819 * std::log(all / (2 * C * C) + 1e-12) + 3 + 12) / 9)); dk = 1 - lin(-std::max(0., t.room + t.keep * hot));
        for (int k = 0; k < 4; k++) { tg[k] = lin(g[k] + (mean - g[k]) * t.tie); ts[k] = lin(t.lift * t.lw[k]); }
    }
};

}  // namespace mlim
}  // namespace al
