// The Master Limiter's other sounds (`alg`, dev_limiter.h): limiters and a clipper by others, written anew here after their sources.
// Each takes the sound already pushed and hands it on `delay` frames late, no sample above the ceiling as far as it can; the Ceiling
// (limiter_core.h) stands behind every one. They take Release (Set::rel) and, where it says so, how much left and right move together.
//
//   zita    Fons Adriaensen's peak limiter (zita-dpl1), as in Robin Gareus' dpl.lv2: src/peaklim.cc
//           Copyright (C) 2010-2018 Fons Adriaensen, (C) 2021 Robin Gareus. GPL-3.0-or-later. https://github.com/x42/dpl.lv2
//   adclip  Airwindows ADClip8 (one stage, "Normal"; its dither is left out), with ClipOnly2 inside
//           Copyright (c) airwindows (Chris Johnson). MIT. https://github.com/airwindows/airwindows
//   smith   the Limiter of Signalsmith Basics: include/signalsmith-basics/limiter.h
//           Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff. MIT. https://github.com/Signalsmith-Audio/basics
//   calf    Calf Studio Gear's lookahead limiter with ASC: src/audio_fx.cpp (lookahead_limiter)
//           Copyright (C) 2001-2010 Krzysztof Foltman, Markus Schmidt, Thor Harald Johansen and others. LGPL-2.0-or-later.
//           https://github.com/calf-studio-gear/calf
// The licence texts: NOTICE.md. Everything is allocated when it is made.
#pragma once
#include <cstring>
#include <memory>
#include "limiter_core.h"

namespace al {
namespace mlim {

struct Algo {
    int delay = 0, stage = 0;   // stage: where its work is shown, 0 Level, 1 Tips, 2 Peaks
    double least = 1;           // the lowest gain since it was last asked
    virtual ~Algo() = default;
    virtual void clear() = 0;
    virtual void run(const Set& s, const float* const x[2], const float* ceil, float* const y[2], int n) = 0;
};

// ---- zita: 1.2 ms ahead, peaks read in pieces of 8 frames; what is under 500 Hz holds the gain longer, so that bass is not followed
struct Zita : Algo {
    struct Hist {   // the smallest of the last `len` values (Histmin)
        float h[32]; int len = 1, hold = 1, w = 0; float vmin = 1;
        void init(int n) { len = hold = n; w = 0; vmin = 1; for (float& v : h) v = 1; }
        float write(float v) {
            const int i = w; h[i] = v;
            if (v <= vmin) { vmin = v; hold = len; }
            else if (--hold == 0) { vmin = v; hold = len; for (int j = 1 - len; j < 0; j++) { v = h[(i + j) & 31]; if (v < vmin) { vmin = v; hold = len + j; } } }
            w = (i + 1) & 31; return vmin;
        }
    };
    double sr; int div1, look, c1, c2; Hist h1, h2; Wait dl[2], pw[2]; Up up[2]; const Kern* pk;
    float m1 = 0, m2 = 0, z1 = 1, z2 = 1, z3 = 1, zlf[2] = {}, w1, w2, wlf, g[32]; int at = 0;
    explicit Zita(double rate) : sr(rate), pk(&peakKern()) {
        div1 = sr > 130000 ? 32 : sr > 65000 ? 16 : 8; look = (int)std::ceil(1.2e-3 * sr / div1) * div1;
        delay = look + div1 + 12; stage = 2; for (int c = 0; c < 2; c++) dl[c].init(delay); clear();
    }
    void clear() override {
        h1.init(look / div1 + 1); h2.init(12); c1 = div1; c2 = 8; m1 = m2 = 0; z1 = z2 = z3 = 1; zlf[0] = zlf[1] = 0; at = 0; least = 1;
        wlf = (float)(6.28 * 500 / sr); w1 = 10.f / look; w2 = w1 / 8; for (float& v : g) v = 1;
        for (int c = 0; c < 2; c++) { std::fill(dl[c].r.begin(), dl[c].r.end(), 0.f); dl[c].p = 0; up[c] = Up(); }
    }
    void run(const Set& s, const float* const x[2], const float* ceil, float* const y[2], int n) override {
        const float w3 = (float)(1 / (.01 * std::max(.1, s.rel) * sr));   // Release: 10 ms in the middle
        for (int i = 0; i < n; i++) {
            const float C = ceil[i], low = s.tp ? C * .5f : 1e9f, gt = 1 / C;
            for (int c = 0; c < 2; c++) {
                const float v = x[c][i]; y[c][i] = dl[c].push(v) * g[at];   // the gain worked out a piece ago
                zlf[c] += wlf * (v - zlf[c]) + 1e-20f; up[c].push(v, low);
                m1 = std::max(m1, up[c].peak(*pk) * gt); m2 = std::max(m2, std::fabs(zlf[c]) * gt);
            }
            if (g[at] < least) least = g[at];
            at++;
            if (--c1) continue;
            c1 = div1; at = 0;
            const float a = h1.write(m1 > 1 ? 1 / m1 : 1); m1 = 0; float b = h2.vmin;
            if (--c2 == 0) { c2 = 8; b = h2.write(m2 > 1 ? 1 / m2 : 1); m2 = 0; }
            for (int k = 0; k < div1; k++) {
                z1 += w1 * (a - z1); z2 += w2 * (b - z2);
                const float z = z2 < z1 ? z2 : z1; z3 += (z < z3 ? w1 : w3) * (z - z3); g[k] = z3;
            }
        }
    }
};

// ---- adclip: a clipper on the samples themselves. A step is held to 0.618 of the ceiling, and the sample that goes into the flat top
// and the one that leaves it are bent towards it (ClipOnly2). Left and right each on their own
struct AdClip : Algo {
    double lastS[2] = {}, dry[2] = {}; bool wasPos[2] = {}, wasNeg[2] = {};   // one frame late at every rate, as the original is
    explicit AdClip(double) { delay = 1; stage = 1; }
    void clear() override { for (int c = 0; c < 2; c++) { lastS[c] = dry[c] = 0; wasPos[c] = wasNeg[c] = false; } least = 1; }
    void run(const Set&, const float* const x[2], const float* ceil, float* const y[2], int n) override {
        const double R = 1.618033988749894, H = 0.618033988749894, S = 0.381966011250105;
        for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) {
            const double C = ceil[i]; double v = x[c][i] / C * R, &last = lastS[c];
            const double was = std::fabs(dry[c]); dry[c] = x[c][i];
            if (v > 4) v = 4; if (v < -4) v = -4;
            if (v - last > H) v = last + H; if (v - last < -H) v = last - H;
            if (wasPos[c]) { if (v < last) last = 1 + v * S; else last = H + last * H; } wasPos[c] = false;
            if (v > R) { wasPos[c] = true; v = 1 + last * S; }
            if (wasNeg[c]) { if (v > last) last = -1 + v * S; else last = -H + last * H; } wasNeg[c] = false;
            if (v < -R) { wasNeg[c] = true; v = -1 + last * S; }
            std::swap(v, last);
            const double o = v * H * C; y[c][i] = (float)o;
            if (was * least > C) least = C / was;   // what it takes off the top
        }
    }
};

// ---- smith: the gain is held over the attack, let go on one curve and smoothed by two averages, on the squared gain
struct Smith : Algo {
    double sr; int att; SlideMin hold[2]; Box s1[2], s2[2]; Wait dl[2]; Up up[2]; const Kern* pk; double rel[2] = {1, 1};
    explicit Smith(double rate) : sr(rate), pk(&peakKern()) { att = (int)std::ceil(5e-3 * sr); delay = att + 12; stage = 0; clear(); }
    void clear() override {
        const int split = (int)std::lround(att * 0.5822419);
        for (int c = 0; c < 2; c++) { hold[c].init(att + (int)std::ceil(5e-3 * sr)); s1[c].init(split + 1, 1); s2[c].init(att - split + 1, 1); dl[c].init(att + 12); up[c] = Up(); rel[c] = 1; }
        least = 1;
    }
    void run(const Set& s, const float* const x[2], const float* ceil, float* const y[2], int n) override {
        const double ln2 = 0.69314718056, slew = ln2 / (.030 * s.rel * sr * 2 + ln2), link = std::max(0., std::min(1., s.linkHits));   // Release: 30 ms on top of attack and hold
        for (int i = 0; i < n; i++) {
            const double C = ceil[i]; double g[2], lo = 1;
            for (int c = 0; c < 2; c++) { up[c].push(x[c][i], s.tp ? (float)(C * .5) : 1e9f); g[c] = C / std::max(C, (double)up[c].peak(*pk)); lo = std::min(lo, g[c]); }
            for (int c = 0; c < 2; c++) {
                double q = g[c] + (lo - g[c]) * link; q *= q;
                q = hold[c].push((float)q); rel[c] += (q - rel[c]) * slew; rel[c] = std::min(q, rel[c]);
                q = std::sqrt(std::max(0., s1[c].push(s2[c].push(rel[c]))));
                const float d = dl[c].push(x[c][i]); y[c][i] = (float)(d * q); if (q < least) least = q;
            }
        }
    }
};

// ---- calf: straight lines down to each peak, 5 ms ahead, and back up. ASC: after many peaks it goes back only as far as their average asks
struct Calf : Algo {
    double sr; int B; std::vector<float> buf[2], top; Wait in[2]; Up up[2]; const Kern* pk; std::vector<int> nextpos; std::vector<double> nextdelta;
    int pos = 0, nextiter = 0, nextlen = 0, ascC = 0; double att = 1, delta = 0, asc = 0;
    explicit Calf(double rate) : sr(rate), pk(&peakKern()) { B = std::max(4, (int)(sr * .005)); for (auto& b : buf) b.assign((size_t)B, 0.f); top.assign((size_t)B, 0.f); for (auto& w : in) w.init(12); nextpos.assign((size_t)B + 2, -1); nextdelta.assign((size_t)B + 2, 0.); delay = B - 1 + 12; stage = 0; }
    void clear() override { for (auto& b : buf) std::fill(b.begin(), b.end(), 0.f); std::fill(top.begin(), top.end(), 0.f); for (int c = 0; c < 2; c++) { std::fill(in[c].r.begin(), in[c].r.end(), 0.f); in[c].p = 0; up[c] = Up(); } std::fill(nextpos.begin(), nextpos.end(), -1); pos = nextiter = nextlen = ascC = 0; att = 1; delta = asc = 0; least = 1; }
    double peakAt(int q) const { return top[(size_t)q]; }   // between the samples too, when True Peak is on
    void run(const Set& s, const float* const x[2], const float* ceil, float* const y[2], int n) override {
        const double per = 1 / (sr * .050 * std::max(.1, s.rel));   // Release: 50 ms in the middle
        auto back = [&](double a, bool useAsc) {
            const double rd = (1 - a) * per;
            if (useAsc && ascC > 0 && asc > 0) { const double avg = ascC / asc; if (avg > a) { const double d = std::max((avg - a) * per, rd / 10); if (d < rd) return d; } }
            return rd;
        };
        for (int i = 0; i < n; i++) {
            const double C = ceil[i], k = 1 / C; const float low = s.tp ? (float)(C * .5) : 1e9f;
            up[0].push(x[0][i], low); up[1].push(x[1][i], low);
            buf[0][(size_t)pos] = (float)(in[0].push(x[0][i]) * k); buf[1][(size_t)pos] = (float)(in[1].push(x[1][i]) * k);
            const double peak = std::max(up[0].peak(*pk), up[1].peak(*pk)) * k; top[(size_t)pos] = (float)peak;
            if (peak > 1) {
                asc += peak; ascC++;
                const double rd = back(1 / peak, false), d = (1 / peak - att) / B;
                if (d < delta) { nextpos[0] = pos; nextpos[1] = -1; nextdelta[0] = rd; nextlen = 1; nextiter = 0; delta = d; }
                else {
                    bool found = false; int q = 0;
                    for (q = nextiter; q < nextiter + nextlen; q++) {
                        const int j = q % B, np = nextpos[(size_t)j]; if (np < 0) continue;
                        const int gap = (B - np + pos) % B; const double pp = peakAt(np); if (gap <= 0 || pp <= 0) continue;
                        const double dd = (1 / peak - 1 / pp) / gap;
                        if (dd < nextdelta[(size_t)j]) { nextdelta[(size_t)j] = dd; found = true; break; }
                    }
                    if (found) {
                        nextlen = q - nextiter + 1;
                        nextpos[(size_t)((nextiter + nextlen) % B)] = pos; nextdelta[(size_t)((nextiter + nextlen) % B)] = rd;
                        nextpos[(size_t)((nextiter + nextlen + 1) % B)] = -1; nextlen++;
                    }
                }
            }
            const int o = (pos + 1) % B; const double op = peakAt(o);
            if (op > 1) { asc -= op; ascC--; if (ascC <= 0) { ascC = 0; asc = 0; } }
            att += delta;
            if (o == nextpos[(size_t)nextiter]) {
                delta = back(att, true);
                if (nextlen > 1) {
                    const int np = nextpos[(size_t)((nextiter + 1) % B)];
                    if (np >= 0) { const int gap = (B + np - o) % B; const double pp = peakAt(np); if (gap > 0 && pp > 0) { const double dd = (1 / pp - att) / gap; if (dd < delta) delta = dd; } }
                }
                nextlen -= 1; nextpos[(size_t)nextiter] = -1; nextiter = (nextiter + 1) % B;
            }
            if (att > 1) { att = 1; delta = 0; nextiter = 0; nextlen = 0; nextpos[0] = -1; }
            if (att <= 0) { att = 1e-13; delta = (1 - att) * per; }
            if (att != 1 && 1 - att < 1e-13) att = 1;
            if (delta != 0 && std::fabs(delta) < 1e-14) delta = 0;
            if (att < least) least = att;
            y[0][i] = (float)(std::max(-1., std::min(1., buf[0][(size_t)o] * att)) * C); y[1][i] = (float)(std::max(-1., std::min(1., buf[1][(size_t)o] * att)) * C);
            pos = o;
        }
    }
};

constexpr int kAlgos = 4;
inline const char* algoId(int k) { static const char* const id[kAlgos] = {"zita", "adclip", "smith", "calf"}; return id[k]; }
// which one a name means; -1: ours
inline int algoOf(const char* name) { for (int k = 0; k < kAlgos; k++) if (!std::strcmp(name, algoId(k))) return k; return -1; }
inline std::unique_ptr<Algo> makeAlgo(int k, double sr) {
    switch (k) { case 0: return std::make_unique<Zita>(sr); case 1: return std::make_unique<AdClip>(sr); case 2: return std::make_unique<Smith>(sr); default: return std::make_unique<Calf>(sr); }
}

}  // namespace mlim
}  // namespace al
