// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Material ('matr', 30 Dec 2026): any sound as if it were bigger, smaller or made of something else, with no delay.
//
//   Pieces     the sound is cut at its own period into pieces two periods long, one starting every period, and each piece is read
//              faster or slower (Size). The pitch stays, because the pieces still come once a period; the colour moves. At Size 0,
//              forward and Repeat 1 the pieces add up to the sound itself, sample for sample. A piece only ever reads what has
//              already been heard, so nothing waits.
//   Repeat     the same piece is read several times before the next one is taken: held, glassy, robot-like, still in tune.
//   Order      every second piece backwards, or pieces from a few periods back, by chance (the same bar, the same chance).
//   Shake      the reading speed wobbles at its own rate, more the louder the sound is.
//   Body       sixteen tones of a material ring along (material_body.h).
//   Level      what comes out is held at the loudness of what went in, so a dial changes the sound, not the volume.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "../../dsp/al_smooth.h"
#include "device.h"
#include "material_body.h"

namespace al {
namespace matr {

struct Matr : Processor {
    const double sr; static constexpr int kSize = 1 << 17, kMask = kSize - 1;
    std::vector<float> mem[2], small; int w = 0, sw = 0, tick = 0, dec; double dsum = 0; int dn = 0;
    double T = 240, Tnew = 240, next = 0, held = 0;
    struct Grain { bool on = false, back = false; double pos = 0; int t = 0, len = 2; } g[4];
    int left = 0, turn = 0, how = 0, mat = 0, rep = 1; long long src = 0; uint32_t rnd = 0x9e3779b9u;
    double size = 0, ring = 50, ratio = 1, phase = 0, shakeHz = 30, eD = 0, eW = 0, env = 0, gain = 1, aL, aG;
    struct Mode { double y1 = 0, y2 = 0, b = 0, a1 = 0, a2 = 0, tb = 0, ta1 = 0, ta2 = 0; } md[2][kModes]; double x1[2] = {0, 0}, x2[2] = {0, 0};
    dsp::Smoother amt, shake, mix, out; bool first = true, dirty = true;
    explicit Matr(RenderContext& c) : sr(c.sampleRate) {
        for (auto& m : mem) m.assign(kSize, 0.f);
        dec = std::max(1, (int)std::lround(sr / 12000)); small.assign(1024, 0.f);
        for (dsp::Smoother* s : {&amt, &shake, &mix, &out}) s->setTime(15, sr);
        aL = 1 - std::exp(-1 / (.08 * sr)); aG = 1 - std::exp(-1 / (.02 * sr));
    }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    double tailSleepSec() const override { return 3; }
    bool runsOnSilence() const override { return true; }
    bool ownGain() const override { return false; }
    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? std::min(b, std::max(a, v)) : d; };
        size = num("size", 0, -100, 100); ring = num("ring", 50, 0, 100); ratio = sizeRatio(size); shakeHz = num("speed", 30, .2, 4000);
        how = p.is("order", "back") ? 1 : p.is("order", "chance") ? 2 : 0; rep = (int)std::lround(num("repeat", 1, 1, 16));
        const int m = bodyOf(p.orStr("body", "wood")); mat = m;
        amt.set(num("amount", 40, 0, 100) / 100); shake.set(num("shake", 0, 0, 100) / 100); mix.set(num("mix", 100, 0, 100) / 100); out.set(std::pow(10.0, num("out", 0, -24, 24) / 20));
        const Body& B = body(mat);
        for (int k = 0; k < 2; k++) for (int i = 0; i < kModes; i++) {
            Mode& q = md[k][i]; const double f = std::min(.45 * sr, modeHz(B, i, size) * (k ? 1.004 + .0009 * i : 1)), t = std::max(.004, modeSecs(B, f, ring));
            const double r = std::exp(-6.91 / (t * sr)), th = 2 * M_PI * f / sr;
            q.tb = modeHz(B, i, size) < .45 * sr ? (1 - r * r) * .5 * modeLevel(i) : 0; q.ta1 = -2 * r * std::cos(th); q.ta2 = r * r;
            if (first) { q.b = q.tb; q.a1 = q.ta1; q.a2 = q.ta2; }
        }
        if (first) { for (dsp::Smoother* s : {&amt, &shake, &mix, &out}) s->snap(s->target); first = false; }
    }
    // the period of what is playing, from a copy at about 12 kHz: the shortest lag that fits nearly as well as the best one
    void listen() {
        constexpr int W = 256; const double fs = sr / dec; const int lo = std::max(8, (int)(fs / 900)), hi = std::min(1023 - W, (int)(fs / 55));
        auto at = [&](int back) { return small[(size_t)((sw - 1 - back) & 1023)]; };
        double e0 = 0; for (int j = 0; j < W; j++) e0 += at(j) * at(j);
        if (e0 < 1e-5) return;
        double score[1024], best = 0;
        for (int L = lo; L <= hi; L++) { double c = 0, e = 0; for (int j = 0; j < W; j += 2) { const double a = at(j), b = at(j + L); c += a * b; e += a * a + b * b; } score[L] = e > 0 ? 2 * c / e : 0; best = std::max(best, score[L]); }
        if (best < .3) { Tnew = sr * .006; return; }      // noise: short pieces of one length
        for (int L = lo + 1; L < hi; L++) if (score[L] > .9 * best && score[L] >= score[L - 1] && score[L] >= score[L + 1]) {
            const double a = score[L - 1], b = score[L], c = score[L + 1], d = a - 2 * b + c, off = d < -1e-9 ? .5 * (a - c) / d : 0;
            Tnew = (L + off) * dec; return;
        }
    }
    void lay(double depth) {
        T = std::min(sr / 55, std::max(sr / 900, Tnew)); const int len = std::max(8, (int)std::lround(2 * T));
        if (left <= 0) { left = rep; src = 0; if (how == 2) { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; src = (long long)(rnd % 7); } held = 0; }
        else held += T;                                      // the same piece again: as far back as has gone by since
        left--; turn++;
        const double top = ratio * std::exp2(.5 * depth), over = std::max(0.0, (top - 1) * len) + (top > 1.0001 ? 4 : 0);
        const bool back = how == 1 && (turn & 1);
        double ago = (double)src * T + held;
        if (back) ago = std::max(ago, 2.0);                  // backwards only ever goes into the past
        else if (ago < over) ago += std::ceil((over - ago) / T) * T;   // whole periods, so it stays in step
        Grain* n = nullptr; for (Grain& a : g) if (!a.on) { n = &a; break; }
        if (!n) { n = &g[0]; for (Grain& a : g) if (a.t > n->t) n = &a; }
        n->on = true; n->back = back; n->len = len; n->t = 0; n->pos = (double)w - ago;
        next += T;
    }
    double read(const std::vector<float>& m, double pos) const {   // four points (Hermite)
        const double f = std::floor(pos); const int i = (int)((long long)f & kMask); const double t = pos - f;
        const double a = m[(size_t)((i - 1) & kMask)], b = m[(size_t)i], c = m[(size_t)((i + 1) & kMask)], d = m[(size_t)((i + 2) & kMask)];
        if (t == 0) return b;
        const double c1 = .5 * (c - a), c2 = a - 2.5 * b + 2 * c - .5 * d, c3 = .5 * (d - a) + 1.5 * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        for (int i = 0; i < n; i++) {
            const double in[2] = {std::isfinite(L[i]) ? L[i] : 0.f, std::isfinite(R[i]) ? R[i] : 0.f};
            mem[0][(size_t)w] = (float)in[0]; mem[1][(size_t)w] = (float)in[1]; mem[0][(size_t)((w + 1) & kMask)] = (float)in[0]; mem[1][(size_t)((w + 1) & kMask)] = (float)in[1];
            dsum += .5 * (in[0] + in[1]); if (++dn >= dec) { small[(size_t)(sw & 1023)] = (float)(dsum / dec); sw++; dsum = 0; dn = 0; }
            if (--tick <= 0) { tick = 480; listen(); }
            const double am = amt.tick(), sh = shake.tick(), mx = mix.tick(), og = out.tick();
            const double pk = std::max(std::fabs(in[0]), std::fabs(in[1])); env += (pk - env) * (pk > env ? .01 : .0006);
            const double depth = sh * std::min(1.0, env * 6);
            if (next <= 0) lay(sh);
            next -= 1;
            double v = ratio; if (depth > 0) { phase += shakeHz / sr; phase -= std::floor(phase); v *= std::exp2(.5 * depth * std::sin(2 * M_PI * phase)); }
            double piece[2] = {0, 0}, cover = 0;
            for (Grain& q : g) if (q.on) {
                const double s = std::sin(M_PI * (double)q.t / q.len), e = s * s;
                for (int k = 0; k < 2; k++) piece[k] += read(mem[k], q.pos) * e;
                cover += e; q.pos += q.back ? -v : v; if (++q.t >= q.len) q.on = false;
            }
            if (cover > 1e-6) { piece[0] /= cover; piece[1] /= cover; }   // the windows add up to one, also when the period moves
            w = (w + 1) & kMask;
            double wet[2], dryP = 0, wetP = 0;
            for (int k = 0; k < 2; k++) {
                const double x = piece[k], d = x - x2[k]; x2[k] = x1[k]; x1[k] = x; double ringv = 0;
                for (Mode& q : md[k]) { q.b += (q.tb - q.b) * .002; q.a1 += (q.ta1 - q.a1) * .002; q.a2 += (q.ta2 - q.a2) * .002;
                    const double y = q.b * d - q.a1 * q.y1 - q.a2 * q.y2; q.y2 = q.y1; q.y1 = y; ringv += y; }
                wet[k] = x * (1 - .75 * am) + ringv * am * 3.5; dryP += in[k] * in[k]; wetP += wet[k] * wet[k];
            }
            eD += (dryP - eD) * aL; eW += (wetP - eW) * aL;
            // nothing changed, nothing to even out: the sound stays exactly itself
            const bool same = am == 0 && sh == 0 && ratio == 1 && rep == 1 && how == 0;
            const double want = !same && eD > 1e-9 && eW > 1e-12 ? std::min(5.0, std::max(.2, std::sqrt(eD / eW))) : 1;
            gain += (want - gain) * aG;
            for (int k = 0; k < 2; k++) { double v = wet[k] * gain; const double av = std::fabs(v); if (av > 1.2) v = std::copysign(1.2 + .8 * std::tanh((av - 1.2) / .8), v);   // a soft ceiling for sudden hits
                const double z = (in[k] + (v - in[k]) * mx) * og; (k ? oR : oL)[i] = (float)z; hi = std::max(hi, (float)std::fabs(z)); }
            lo = std::max(lo, (float)pk);
        }
        if ((cnt += n) >= 512) { rr[0] = lo; rr[1] = hi; rr[2] = (float)(sr / std::max(1.0, T)); lo = hi = 0; cnt = 0; seq_++; }
        if (n && (!std::isfinite(oL[n - 1]) || !std::isfinite(oR[n - 1]))) { for (auto& a : md) for (Mode& q : a) q.y1 = q.y2 = 0; eD = eW = 0; gain = 1; for (int i = 0; i < n; i++) oL[i] = oR[i] = 0; }
    }
    void flushTiny() override { for (auto& a : md) for (Mode& q : a) { if (std::fabs(q.y1) < 1e-30) q.y1 = 0; if (std::fabs(q.y2) < 1e-30) q.y2 = 0; } if (eD < 1e-30) eD = 0; if (eW < 1e-30) eW = 0; if (env < 1e-30) env = 0; }
    // for the picture: how loud the sound goes in and comes out, and the pitch the pieces follow
    float rr[3] = {0, 0, 0}, lo = 0, hi = 0; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 3; i++) o[i] = rr[i]; return 3; }
};

}  // namespace matr
}  // namespace al
