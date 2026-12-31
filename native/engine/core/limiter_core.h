// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The sound of the Master Limiter (dev_limiter.h, 27 Dec 2026): four stages one after the other, each for its own length of time.
//   1 Level    slow and always linked: what stands longer than a tip (1 ms) comes down before it arrives, and goes back at two speeds.
//              It leaves the Tips only as much as they are willing to cut at the moment
//   2 Tips     a clipper between the samples (8x). Only what is cut goes through its low pass, so the rest of the sound is untouched.
//              It listens whether the music hides the cut (in four ranges), and hands the work to the other stages where it does not.
//              Clean cuts nothing
//   3 Peaks    a fast limiter for what the clipper leaves over: a peak on its own is let go within milliseconds, one that rides on
//              a low wave is held, so that bass is not heard in everything else
//   4 Ceiling  the last tenth of a dB, for certain (true peak)
// The last 0.05 dB of every stage go back slowly, so that a steady tone stays a steady tone (-105 dB and less beside it in Clean).
// Quick (for playing live) is 1 and 4 alone, 2 ms late instead of about 10.
// Everything is allocated when it is made. Numbers it is steered by may change with every block.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace al {
namespace mlim {

inline double lin(double d) { return std::exp(d * 0.11512925464970229); }
inline double db(double v) { return v > 1e-9 ? 8.685889638065037 * std::log(v) : -180; }

struct SlideMin {   // the smallest of the last W values
    std::vector<float> v; std::vector<uint32_t> at; uint32_t h = 0, t = 0, W = 1, M = 1, n = 0;
    void init(int w) { W = (uint32_t)std::max(1, w); M = 2; while (M < W + 2) M *= 2; v.assign(M, 0.f); at.assign(M, 0); M--; h = t = n = 0; }
    float push(float x) {
        while (t != h && v[(t - 1) & M] >= x) t--;
        v[t & M] = x; at[t & M] = n; t++;
        while (n - at[h & M] >= W) h++;
        n++; return v[h & M];
    }
};
struct Box {   // the average of the last W, summed afresh each round so that nothing drifts
    std::vector<float> r; double s = 0, f = 0, k = 1; int p = 0, W = 1;
    void init(int w, float x) { W = std::max(1, w); r.assign((size_t)W, x); s = (double)x * W; f = 0; p = 0; k = 1. / W; }
    double push(double x) { const float y = (float)x; s += y - r[(size_t)p]; f += y; r[(size_t)p] = y; if (++p == W) { p = 0; s = f; f = 0; } return s * k; }
};
struct Wait {
    std::vector<float> r; int p = 0;
    void init(int d) { r.assign((size_t)std::max(1, d + 1), 0.f); p = 0; }
    float push(float x) { r[(size_t)p] = x; if (++p == (int)r.size()) p = 0; return r[(size_t)p]; }
    float before() const { return r[(size_t)p]; }   // what comes out next
};
struct Kern {   // 8 points between two samples, 24 taps each, laid out so that the 8 are worked out side by side
    float h[24][8];
    Kern(double fc, double be) {
        auto I0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= x / (2 * k); t *= x / (2 * k); s += t; } return s; };
        for (int p = 0; p < 8; p++) {
            double a[24], sum = 0;
            for (int k = 0; k < 24; k++) {
                const double x = (k - 11) - p / 8.0, w = x / 12.0, win = std::fabs(w) < 1 ? I0(be * std::sqrt(1 - w * w)) / I0(be) : 0;
                a[k] = (std::fabs(x) < 1e-9 ? 2 * fc : std::sin(2 * 3.14159265358979 * fc * x) / (3.14159265358979 * x)) * win; sum += a[k];
            }
            for (int k = 0; k < 24; k++) h[k][p] = (float)(a[k] / sum);
        }
    }
};
inline const Kern& cutKern() { static const Kern k(.46, 7); return k; }    // the clipper's
inline const Kern& peakKern() { static const Kern k(.5, 4); return k; }    // for reading peaks: open up to the top
struct Up {   // the last 24 samples and what stands between them, 12 frames late
    float q[48] = {}; int w = 0; bool hot = false;
    // hot: something above twice `low` can stand between the two samples in the middle. Only then is it worked out
    void push(float x, float low) { q[w] = q[w + 24] = x; if (++w == 24) w = 0; hot = std::max(std::fabs(q[w + 11]), std::fabs(q[w + 12])) >= low; }
    void all(const Kern& kn, float* o) const {
        const float* x = q + w; float a[8] = {};
        for (int k = 0; k < 24; k++) { const float v = x[k]; for (int p = 0; p < 8; p++) a[p] += v * kn.h[k][p]; }
        for (int p = 0; p < 8; p++) o[p] = a[p];
    }
    float peak(const Kern& kn) const {   // the largest between the sample 12 back and the next one
        float m = std::max(std::fabs(q[w + 11]), std::fabs(q[w + 12])); if (!hot) return m;
        float o[8]; all(kn, o); for (int p = 1; p < 8; p++) m = std::max(m, std::fabs(o[p])); return m;
    }
};

struct Set {
    double gain = 0, ceil = -1;                       // dB
    double tips = 2, peaks = .5, hide = -24, duty = .3;   // the character: see style()
    double relF = 60, relS = 250;                     // how fast Level goes back, ms
    double pkF = 5, pkS = 30, pkLow = 200, pkRide = .5;   // Peaks: back at two speeds (ms); slowly (ms) where the peak rides on a low wave this high (of the ceiling)
    double round = 1;                                 // a top this close over its body is body too: the round top of a bass wave is no tip (Clean)
    double rel = 1;                                   // Release as a factor, a quarter to four: for the other algorithms
    double linkHits = .5, linkBody = 1;               // how much left and right move together, 0..1
    bool tp = true;                                   // true peak: between the samples too
    bool light = false;                               // for a track (quick): only the Ceiling looks between the samples, and only close to it. Half the work
    bool lvl = true, tip = true, pks = true;          // a stage that is off lets everything through, as late as before
    // 0 Clean, 1 Punch, 2 Loud, and everything between (measured: no bad spot on the way)
    void style(double s, double release) {
        static const double T[3][7] = {{2, 2, -60, .06, 60, 250, 1.12}, {2, .5, -22, .3, 60, 250, 1}, {3, 0, -18, .8, 40, 150, 1}};
        s = std::max(0., std::min(2., s)); const int i = s >= 1 ? 1 : 0; const double f = s - i; double* o[7] = {&tips, &peaks, &hide, &duty, &relF, &relS, &round};
        for (int k = 0; k < 7; k++) *o[k] = T[i][k] + (T[i + 1][k] - T[i][k]) * f;
        const double r = std::pow(4., std::max(-1., std::min(1., release))); relF *= r; relS *= r; rel = r;   // Release: a quarter to four times
    }
};
struct Work { float level = 0, tips = 0, peaks = 0, ceil = 0; };   // the most each stage took, dB (<= 0)

// 4 the Ceiling, also what stands behind every other algorithm (limiter_algos.h): nothing leaves above C
struct Ceiling {
    int delay = 0; double least = 1;
    void init(double sr) {
        const int tL = std::max(2, (int)std::lround(.5 * sr / 1000));
        for (int c = 0; c < 2; c++) { tu[c] = Up(); tx[c].init(tL - 1 + 12); }
        tm.init(tL + 6); t1.init(tL / 2, 1); t2.init(tL - tL / 2 + 1, 1); te = 0; least = 1; delay = tL - 1 + 12; pk = &peakKern(); tk = 1 - std::exp(-1000 / (8 * sr));
    }
    void step(double C, bool tp, const double* z, float* y0, float* y1, double aim = .9995, double from = .5) {
        const float low = tp ? (float)(C * from) : 1e9f;
        float q = 0; for (int c = 0; c < 2; c++) { tu[c].push((float)z[c], low); q = std::max(q, tu[c].peak(*pk)); }
        const double g4 = tm.push(q > C * aim ? (float)(C * aim / q) : 1.f), h = g4 >= 1 ? 0 : db(g4); te = h < te ? h : te + (h - te) * tk * (h - te < .05 ? .02 : 1);   // the last 0.05 dB slowly, see Core::back if (te > -1e-7) te = 0;
        const double gg = t2.push(t1.push(te == 0 ? 1 : lin(te))); if (gg < least) least = gg;
        *y0 = (float)std::max(-C, std::min(C, tx[0].push((float)z[0]) * gg)); *y1 = (float)std::max(-C, std::min(C, tx[1].push((float)z[1]) * gg));
    }
private:
    const Kern* pk = nullptr; Up tu[2]; SlideMin tm; Box t1, t2; Wait tx[2]; double te = 0, tk = 0;
};

struct Core {
    double sr; bool quick; int delay = 0; Work work;
    // ahead: how far Level looks ahead, ms (5 for ours; the characters, which are late already, take less)
    explicit Core(double rate, bool q, double ahead = 5) : sr(rate), quick(q), ck(&cutKern()), pk(&peakKern()) {
        auto fr = [&](double ms) { return std::max(2, (int)std::lround(ms * sr / 1000)); };
        const int La = fr(quick ? 1 : ahead), Op = quick ? 1 : std::max(1, (int)std::lround(.001 * sr)), A = La * 2 / 3;
        for (int k = 0; k < 4; k++) { ep[k].init(Op); dl[k].init(Op); }
        for (int c = 0; c < 2; c++) { hb[c].init(La + 12 + fr(25)); ht[c].init(La + 1); a1[c].init(A, 1); a2[c].init(La - A + 1, 1); }
        const int dS = La - 1 + Op - 1 + 12, fL = fr(1.5);
        for (int c = 0; c < 2; c++) {
            x1[c].init(dS); ld[c].init(12); xt[c].init(Op - 1); cw[c].init(23);
            fm[c].init(fL + fr(4)); f1[c].init(fL / 2, 1); f2[c].init(fL - fL / 2 + 1, 1); fx[c].init(fL - 1 + 12);
        }
        last.init(sr); delay = dS + last.delay + (quick ? 0 : 23 + fL - 1 + 12);
        op = Op; fmW[0] = (uint32_t)(fL + fr(1)); fmW[1] = (uint32_t)(fL + fr(4)); klf = 1 - std::exp(-2 * 3.14159265358979 * 150 / sr);
        const double f[4] = {350, 1000, 3000, 8000}; for (int k = 0; k < 4; k++) bk[k] = (float)(1 - std::exp(-2 * 3.14159265358979 * f[k] / sr));
        kc = tc(400); kd = tc(60); fkc = tc(120); kh = (float)tc(40);
    }
    // x is already as loud as it shall be pushed; C, the ceiling (linear), may move with every frame
    void run(const Set& s, const float* const x[2], const float* ceil, float* const y[2], int n) {
        const double kf = tc(s.relF), ks = tc(s.relS), T = quick ? 0 : s.tips, P0 = std::min(s.peaks, T), k0 = lin(P0), knl = lin(-1), lb = std::max(0., std::min(1., s.linkBody)), lh = std::max(0., std::min(1., s.linkHits));
        const bool one = lb >= 1;
        pkf = tc(s.pkF); pks = tc(s.pkS); pkl = tc(s.pkLow);
        for (int i = 0; i < n; i++) {
            const double C = ceil[i], room = roomNow; const float low = (float)(C * .5);
            // 1 Level
            double need[2], z[2];
            for (int c = 0; c < 2; c++) {
                const float v = x[c][i]; float body = std::fabs(v), p;
                if (op > 1) { body = 0; for (int g = 0; g < 2; g++) { const int k = c * 2 + g; body = std::max(body, -dl[k].push(-ep[k].push(std::max(0.f, g ? -v : v)))); } }
                if (s.light) p = xt[c].push(ld[c].push(std::fabs(v))); else { pu[c].push(v, s.tp ? low : 1e9f); p = xt[c].push(pu[c].peak(*pk)); }
                const double top = std::min((double)p, body * s.round), nb = top > C ? C / top : 1, nt = p > C * room ? C * room / p : 1;
                need[c] = std::min(hb[c].push((float)nb), ht[c].push((float)nt));
            }
            const double both = std::min(need[0], need[1]); double gl[2] = {1, 1};
            for (int c = 0; c < (one ? 1 : 2); c++) {
                const double m = one ? both : both + (need[c] - both) * (1 - lb);
                e[c] = back(e[c], m >= 1 ? 0 : db(m), sl[c], kf, ks); sl[c] += (e[c] - sl[c]) * kc; if (e[c] > -1e-7) e[c] = 0;
                gl[c] = a2[c].push(a1[c].push(e[c] == 0 || !s.lvl ? 1 : lin(e[c]))); least(lv, gl[c]);
            }
            if (one) { gl[1] = gl[0]; e[1] = e[0]; sl[1] = sl[0]; }
            for (int c = 0; c < 2; c++) z[c] = x1[c].push(x[c][i]) * gl[c];
            if (!quick) { tips(s, C, T, k0, P0, knl, z); peaks(C, lh, s, low, z); }
            last.step(C, s.tp, z, &y[0][i], &y[1][i], .9995, s.light ? .75 : .5);
        }
        cv = last.least; last.least = 1;
        work.level = std::min(work.level, (float)db(lv)); work.tips = std::min(work.tips, (float)db(tv)); work.peaks = std::min(work.peaks, (float)db(pv)); work.ceil = std::min(work.ceil, (float)db(cv));
        lv = tv = pv = cv = 1;
    }

private:
    const Kern *ck, *pk; int op = 1, wait = 0; uint32_t fmW[2] = {1, 1}; double q1[2] = {}, q2[2] = {}, klf = 0, roomNow = 1, pkf = 0, pks = 0, pkl = 0;   // pointers, so that a fresh one can be copied over a used one without allocating
    double kc, kd, fkc; float kh, bk[4];
    double lv = 1, tv = 1, pv = 1, cv = 1;
    SlideMin ep[4], dl[4], hb[2], ht[2]; Box a1[2], a2[2]; Wait x1[2], xt[2]; Up pu[2]; Wait ld[2]; double e[2] = {}, sl[2] = {};
    Up cu[2]; float er[2][24][8] = {}; bool used[2][24] = {}; int ew = 0, idle = 9999; Wait cw[2];
    float l1[4][4] = {}, l2[4][4] = {}, be[4][4] = {}; double dep = 0, dut = 0; uint32_t cn = 0;
    Up fu[2]; SlideMin fm[2]; Box f1[2], f2[2]; Wait fx[2]; double fe[2] = {}, fs[2] = {};
    Ceiling last;

    double tc(double ms) const { return 1 - std::exp(-1000 / (ms * sr)); }
    static void least(double& a, double b) { if (b < a) a = b; }
    // two speeds back up: quickly to where it has been lately, slowly from there
    // The last 0.05 dB go back fifty times slower: a steady tone is read a hair differently wave by wave, and the gain would
    // tremble with it
    static double back(double at, double to, double lately, double fast, double slow) { return to <= at ? to : at + (to - at) * (at < lately ? fast : slow) * (to - at < .05 ? .02 : 1); }

    // 2 the Tips
    void tips(const Set& s, double C, double T, double k0, double P0, double knl, double* z) {
        if (s.hide <= -59.5) dep = 0;   // Clean: nothing is cut at all
        const double K0 = C * k0, open = dep * std::max(0., 1 - dut / s.duty);
        if (!(cn & 15)) roomNow = lin(P0 + open * (T - P0));   // Level leaves the Tips only what they are willing to cut now
        const double Kc = C * (open <= 0 ? lin(T + 1) : lin(P0 + (1 - open) * (T - P0 + 1))), Kt = Kc * knl;
        const float low = (float)(std::min(Kt, K0) * .5); bool over = false; float top = 0; double most = 1;
        for (int c = 0; c < 2; c++) {
            cu[c].push((float)z[c], low); float* o = er[c][ew];
            used[c][ew] = false; if (!cu[c].hot || !s.tip) continue;
            float v[8]; cu[c].all(*ck, v);
            for (int p = 0; p < 8; p++) {
                const float a = std::fabs(v[p]); top = std::max(top, a);
                if (a <= Kt) { v[p] = 0; continue; }
                const double to = Kt + (Kc - Kt) * std::tanh((a - Kt) / (Kc - Kt)); v[p] = (float)(v[p] < 0 ? to - a : a - to); used[c][ew] = over = true; most = std::max(most, a / to);
            }
            if (used[c][ew]) for (int p = 0; p < 8; p++) o[p] = v[p];
        }
        dut += ((top > K0 * 1.01 ? 1. : 0.) - dut) * kd;
        if (over) { idle = 0; if (1 / most < tv) tv = 1 / most; } else if (idle < 1 << 30) idle++;
        float in[4];
        for (int c = 0; c < 2; c++) {
            const float dry = cw[c].push((float)z[c]); double q = 0;
            if (idle < 26) {   // what was cut, through the low pass, the newest first
                float a[8] = {};
                for (int k = 0, at = ew; k < 24; k++, at = at ? at - 1 : 23) { if (!used[c][at]) continue; const float *h = ck->h[k], *u = er[c][at]; for (int p = 0; p < 8; p++) a[p] += h[p] * u[p]; }
                for (int p = 0; p < 8; p++) q += a[p];
                q /= 8;
            }
            z[c] = dry - q; in[c] = (float)-q; in[c + 2] = (float)z[c];
        }
        if (++ew == 24) ew = 0;
        cn++;
        // does the music hide it? What was cut against the music, in four ranges, over the last moment
        if (s.hide >= 0 || (dep <= 0 && idle > (int)(.5 * sr))) return;
        float a[4] = {in[0], in[1], in[2], in[3]};
        for (int k = 3; k >= 0; k--) for (int j = 0; j < 4; j++) {
            l1[k][j] += (a[j] - l1[k][j]) * bk[k]; l2[k][j] += (l1[k][j] - l2[k][j]) * bk[k];
            const float d = a[j] - 2 * l1[k][j] + l2[k][j]; a[j] = l2[k][j]; be[k][j] += (d * d - be[k][j]) * kh;   // above this edge, and what is under it goes on
        }
        if (cn & 15) return;
        double o = -99; for (int k = 0; k < 4; k++) o = std::max(o, 4.342944819 * std::log((be[k][0] + be[k][1] + 1e-14) / (be[k][2] + be[k][3] + 1e-10)) - s.hide);
        dep = std::max(0., std::min(1., dep - (o > 0 ? std::min(o, 12.) * 2 : std::max(o, -12.) * .05) * 16 / sr));
    }
    // 3 the Peaks
    void peaks(double C, double link, const Set& s, float low, double* z) {
        float nd[2]; double lf = 0;
        for (int c = 0; c < 2; c++) {
            fu[c].push((float)z[c], s.tp ? low : 1e9f); const float q = fu[c].peak(*pk); nd[c] = q > C ? (float)(C / q) : 1.f;
            q1[c] += klf * (z[c] - q1[c]); q2[c] += klf * (q1[c] - q2[c]); lf = std::max(lf, std::fabs(q2[c]));
        }
        const float both = std::min(nd[0], nd[1]);
        // A peak that rides on a low wave comes again with the next wave: then the gain waits (20 ms) and goes back slowly, or the
        // bass would be heard in everything else. A peak on its own is let go at once
        if (both < 1 && lf > C * s.pkRide) wait = (int)(.020 * sr); else if (wait > 0) wait--;
        const double pf = wait > 0 ? pkl : pkf, ps = wait > 0 ? pkl : pks;
        for (int c = 0; c < 2; c++) {
            fm[c].W = fmW[wait > 0];   // held 1 ms, 4 ms on a low wave
            const float g = link >= 1 || nd[c] == both ? both : std::min(nd[c], (float)(std::pow((double)both, link) * std::pow((double)nd[c], 1 - link))), h = fm[c].push(g);
            fe[c] = back(fe[c], h >= 1 ? 0 : db(h), fs[c], pf, ps); fs[c] += (fe[c] - fs[c]) * fkc; if (fe[c] > -1e-7) fe[c] = 0;
            const double gg = f2[c].push(f1[c].push(fe[c] == 0 || !s.pks ? 1 : lin(fe[c]))); least(pv, gg); z[c] = fx[c].push((float)z[c]) * gg;
        }
    }
};

}  // namespace mlim
}  // namespace al
