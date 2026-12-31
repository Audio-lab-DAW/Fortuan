// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Chop ('chop', 28 Dec 2026): cuts what was just played into pieces of a note value, moves their pitch and lays them after it. What
// comes out goes back in, so every repeat is cut and moved again: the row climbs or sinks.
//
//   A piece    starts on the song's grid (chop_plan.h says which, from where, which way) and is as long as the grid's step plus its edge.
//              It is read with a 32-tap sinc whose cut-off follows the speed, so nothing folds back.
//   The edge   from 4 ms to half a step. Two neighbours that are one sound add up by their gains, two that are not by their powers.
//   Repeats    the pieces go round under a limit that only turns down (no curve, so no false tones), rounded a little at both ends.
//   Make room  the pieces step back while something is played.
#pragma once
#include <algorithm>
#include <cmath>
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_smooth.h"
#include "chop_plan.h"
#include "device.h"
#include "tape_read.h"

namespace al {
namespace chop {

struct Chop : Processor {
    RenderContext& c; const double sr; tape::Ring mem;
    struct Grain { bool on = false, one = false; double pos = 0, v = 1; int t = 0, len = 0, edge = 1, side = 0; double fade = 1; } g[8];
    double cut = .25, after = .75, semi = 12, soft = .5, scat = 0; int dir = 0; bool sides = true, first = true, dirty = true; long long last = INT64_MIN;
    dsp::Smoother rep, room, mix; double env = 0, top = 1e-4, lim = 1, eA, eR, forget, lR; double co[2][5], z[2][2][2] = {};
    explicit Chop(RenderContext& cx) : c(cx), sr(cx.sampleRate) {
        mem.make(20 * sr); dsp::sincBank(); dsp::FracKernel::get(); for (dsp::Smoother* s : {&rep, &room, &mix}) s->setTime(12, sr);
        auto k = [&](double ms) { return 1 - std::exp(-1 / (ms * .001 * sr)); }; eA = k(4); eR = k(140); lR = k(120); forget = std::exp(-1 / (6 * sr));
        dsp::Biquad::lowpass(std::min(9500., .42 * sr), .6, sr).coefs(co[0]); dsp::Biquad::highpass(150, .6, sr).coefs(co[1]);
    }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return 60 / std::max(20., double(c.bpm)) * after * 14 + 1; }
    bool yes(const char* k) const { const auto t = p.at(k).t; return t == JValue::Undefined || t == JValue::Null || p.truthy(k); }
    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? std::min(b, std::max(a, v)) : d; };
        cut = cutBeats(p.orStr("cut", "1/16")); after = afterBeats(p.orStr("after", "1/8d")); semi = std::round(num("pitch", 12, -12, 12)); soft = num("soft", 50, 0, 100) / 100; scat = num("scat", 0, 0, 100) / 100;
        dir = p.is("dir", "back") ? 1 : p.is("dir", "both") ? 2 : 0; sides = yes("sides");
        rep.set(num("rep", 45, 0, 100) / 100); room.set(num("room", 40, 0, 100) / 100); mix.set(num("mix", 35, 0, 100) / 100);
        if (first) { for (dsp::Smoother* s : {&rep, &room, &mix}) s->snap(s->target); first = false; }
    }
    void lay(long long st, double beat) {      // `beat` frames: how long a beat is
        const Piece q = pieceAt(st, after, dir, scat, sides); if (!q.there) return;
        Grain* n = nullptr; for (Grain& a : g) if (!a.on) { n = &a; break; }
        if (!n) { n = &g[0]; for (Grain& a : g) if (a.t > n->t) n = &a; }
        const double r = std::exp2(semi / 12), step = cut * beat; Grain a; a.on = true; a.edge = (int)std::max(.004 * sr, step * (.03 + .47 * soft * soft)); a.len = (int)step + a.edge;
        const double least = 24 + (q.back ? 0 : std::max(0., (r - 1) * a.len)), ago = std::max(least, q.ago * beat), whole = std::floor(ago + .5);
        a.v = q.back ? -r : r; a.pos = q.back ? -whole + std::max(0., std::min(whole - 24, step * r)) : -whole; a.side = q.side;
        a.one = !q.back && semi == 0 && scat == 0 && !sides; *n = a;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        const double bpm = double(c.bpm) > 1 ? double(c.bpm) : 120, beat = 60 / bpm * sr, b0 = double(c.beat0) + (winStart + winOff) / beat;
        for (int i = 0; i < n; i++) {
            const long long st = (long long)std::floor((b0 + i / beat) / cut + 1e-7);
            if (st != last) { last = st; lay(st, beat); }
            double a = 0, b = 0;
            for (Grain& q : g) if (q.on) {
                double x, y; const double f = std::floor(q.pos); mem.readAt(mem.w + 1 + (unsigned)(long long)f, q.pos - f, q.v, x, y); q.pos += q.v - 1;   // pos: from the frame that comes next
                double e = q.t < q.edge ? (q.t + .5) / q.edge : q.t > q.len - q.edge ? (q.len - q.t - .5) / q.edge : 1; e = q.one ? e * e * (3 - 2 * e) : std::sin(e * M_PI / 2);
                a += x * e * (q.side > 0 ? .3 : 1); b += y * e * (q.side < 0 ? .3 : 1); if (++q.t >= q.len) q.on = false;
            }
            double w[2] = {a, b}; for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) { double* s = z[k][j]; const double* C = co[j]; const double v = C[0] * w[k] + s[0]; s[0] = C[1] * w[k] - C[3] * v + s[1]; s[1] = C[2] * w[k] - C[4] * v; w[k] = v; }
            const double l = L[i], r = R[i], m = .5 * std::fabs(l + r); env += (m - env) * (m > env ? eA : eR); top = std::max(std::max(top * forget, 1e-4), env);
            const double fb = rep.tick() * (sides ? .92 : .8), pk = std::max(std::fabs(w[0]), std::fabs(w[1])) * fb, want = pk > 1 ? 1 / pk : 1; lim += (want - lim) * (want < lim ? .05 : lR);
            mem.push((float)(l + w[0] * fb * lim), (float)(r + w[1] * fb * lim));
            const double du = 1 - room.tick() * .92 * std::min(1., env / top * 1.4), mx = mix.tick(), dk = mx < .5 ? 1 : 2 - mx * 2, wk = (mx < .5 ? mx * 2 : 1) * 1.5 * du;
            oL[i] = (float)(l * dk + w[0] * wk); oR[i] = (float)(r * dk + w[1] * wk);
            w0 = std::max(w0, (float)std::max(std::fabs(l), std::fabs(r))); w1 = std::max(w1, (float)(std::max(std::fabs(w[0]), std::fabs(w[1])) * du)); w2 = (float)du;
        }
        if ((cnt += n) >= 512) { rr[0] = w0; rr[1] = w1; rr[2] = w2; rr[3] = (float)(b0 + n / beat); w0 = w1 = 0; cnt = 0; seq_++; }
    }
    void flushTiny() override { for (auto& a : z) for (auto& b : a) for (double& v : b) if (std::fabs(v) < 1e-30) v = 0; }
    // for the picture: how loud the sound and the pieces are, and how far the pieces stepped back (1: not at all), the song's beat
    float rr[4] = {0, 0, 1, 0}, w0 = 0, w1 = 0, w2 = 1; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 4; i++) o[i] = rr[i]; return 4; }
};

}  // namespace chop
}  // namespace al
