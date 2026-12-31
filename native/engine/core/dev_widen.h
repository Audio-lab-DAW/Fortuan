// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Widen ('widen', 28 Dec 2026): two copies of the sound, a little higher on the left and a little lower on the right.
//
//   A copy      two read heads half a window apart on a short memory, each running a little faster (or slower) than the song and faded
//               to nothing where it jumps back; a longer window for a smaller shift, and the gains follow how alike the two reads
//               are, so a held note does not beat. Reads by the 12-tap sinc.
//   They move   steady; drifting (slow waves by the song's place); or every hit gets two copies of its own.
//   Only above  the copies leave the lows alone.
//   Safe in mono   only the difference of the two copies is added, to one side and against it on the other: in mono nothing of it is
//               left and the sound is what it was.
#pragma once
#include <cmath>
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_smooth.h"
#include "device.h"
#include "tape_read.h"

namespace al {
namespace widen {

inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }

struct Widen : Processor {
    RenderContext& c; const double sr; tape::Ring mem;
    struct Copy { double ph = 0, cents = 0, d = 0, like = 0, want = 0; double z[4] = {0, 0, 0, 0}; int look = 0; } cp[2];
    dsp::Smoother mix, ct, gap, foc, safe; double hf = 0, hs = 0, hA, hR, hB, gl, gc; int hw = 0, at = 0; unsigned hn = 0; int how = 0; bool first = true, dirty = true; double co[5];
    explicit Widen(RenderContext& cx) : c(cx), sr(cx.sampleRate) {
        mem.make(.22 * sr); for (dsp::Smoother* s : {&mix, &ct, &gap, &foc, &safe}) s->setTime(20, sr); dsp::FracKernel::get();
        auto k = [&](double ms) { return 1 - std::exp(-1 / (ms * .001 * sr)); }; hA = k(1); hR = k(40); hB = k(90); gl = k(35); gc = k(6); cp[1].ph = .25;
    }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    bool yes(const char* k) const { const auto t = p.at(k).t; return t == JValue::Undefined || t == JValue::Null || p.truthy(k); }
    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? cl(v, a, b) : d; };
        mix.set(num("width", 60, 0, 100) / 100); ct.set(num("cents", 9, 0, 40)); gap.set(num("gap", 15, 3, 45)); foc.set(std::log(num("above", 280, 30, 3000))); safe.set(yes("safe") ? 1 : 0);
        how = p.is("how", "drift") ? 1 : p.is("how", "hits") ? 2 : 0;
        if (first) { for (dsp::Smoother* s : {&mix, &ct, &gap, &foc, &safe}) s->snap(s->target); cp[0].d = gap.v * .001 * sr; cp[1].d = cp[0].d * 1.37; cp[0].cents = ct.v; cp[1].cents = -ct.v * .9; first = false; corner(); }
    }
    void corner() { dsp::Biquad::highpass(std::exp(foc.v), .7071067811865476, sr).coefs(co); }
    static double rnd(unsigned h, unsigned s) { uint32_t x = (h + 1) * 2654435761u + s * 0x9E3779B9u; x ^= x >> 15; x *= 2246822519u; x ^= x >> 13; return x / 4294967296.0; }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        const double bpm = double(c.bpm) > 1 ? double(c.bpm) : 120, bpf = bpm / 60 / sr, b0 = double(c.beat0) + (winStart + winOff) * bpf;
        for (int i = 0; i < n; i++) {
            const double l = L[i], r = R[i]; mem.push((float)l, (float)r);
            const double a = .5 * std::fabs(l + r); hf += (a - hf) * (a > hf ? hA : hR); const bool hit = hw <= 0 && hf > hs * 1.7 + .012; hs += (hf - hs) * hB; if (hit) { hw = (int)(.09 * sr); hn = (unsigned)(long long)std::floor((b0 + i * bpf) * 8 + .5); } else if (hw > 0) hw--;
            const double wd = mix.tick(), cents = ct.tick(), g = gap.tick() * .001 * sr, sf = safe.tick(); if (foc.moving()) { foc.tick(); if ((at & 15) == 0) corner(); }
            at++;
            double want[2] = {cents, -cents * .9}, dl[2] = {g, g * 1.37};
            if (how == 1) { const double t = (b0 + i * bpf) * M_PI / 8; want[0] *= 1 + .7 * std::sin(t * 3 / 2) + .3 * std::sin(t * 7 / 2 + 1); want[1] *= 1 + .7 * std::sin(t * 2 + 2) + .3 * std::sin(t * 9 / 2); dl[0] *= 1 + .25 * std::sin(t); dl[1] *= 1 + .25 * std::sin(t + 2.1); }
            else if (how == 2) { want[0] *= .4 + 1.6 * rnd(hn, 0); want[1] *= .4 + 1.6 * rnd(hn, 1); dl[0] *= .5 + rnd(hn, 2); dl[1] *= .6 + 1.2 * rnd(hn, 3); }
            double y[2];
            for (int k = 0; k < 2; k++) {
                Copy& q = cp[k]; q.cents += (want[k] - q.cents) * gc; q.d += (std::min(dl[k], .075 * sr) - q.d) * gl;
                const double W = .06 * sr, ratio = std::exp2(q.cents / 1200); q.ph += (1 - ratio) / W; q.ph -= std::floor(q.ph);
                const double p2 = q.ph < .5 ? q.ph + .5 : q.ph - .5, d1 = q.d + 8 + q.ph * W, d2 = q.d + 8 + p2 * W;
                double al1, al2, bl1, bl2; mem.read(d1, al1, bl1); mem.read(d2, al2, bl2);
                if (q.look-- <= 0) { q.look = 256; q.want = std::max(0.0, tape::likeness(mem, d1, d2, (int)(.012 * sr))); } q.like += (q.want - q.like) * .004;
                double g1 = std::sin(M_PI * q.ph); g1 *= g1; const double g2 = 1 - g1, nn = 1 / std::sqrt(g1 * g1 + g2 * g2 + 2 * g1 * g2 * q.like);
                double x = ((k ? bl1 : al1) * g1 + (k ? bl2 : al2) * g2) * nn;
                const double v = co[0] * x + q.z[0]; q.z[0] = co[1] * x - co[3] * v + q.z[1]; q.z[1] = co[2] * x - co[4] * v; y[k] = v;
            }
            const double s = .5 * (y[0] - y[1]) * 1.44, k = wd * 1.35; double cl_ = y[0] + (s - y[0]) * sf, cr = y[1] + (-s - y[1]) * sf; cl_ *= k; cr *= k;
            const double dry = 1 - wd * .16; oL[i] = (float)(l * dry + cl_); oR[i] = (float)(r * dry + cr);
            w0 = std::max(w0, (float)std::max(std::fabs(l), std::fabs(r))); w1 = std::max(w1, (float)std::fabs(cl_)); w2 = std::max(w2, (float)std::fabs(cr));
        }
        if ((cnt += n) >= 512) { const float v[7] = {w0, w1, w2, (float)cp[0].cents, (float)cp[1].cents, (float)(cp[0].d / sr * 1000), (float)(cp[1].d / sr * 1000)}; for (int i = 0; i < 7; i++) rr[i] = v[i]; w0 = w1 = w2 = 0; cnt = 0; seq_++; }
    }
    void flushTiny() override { for (auto& q : cp) for (double& v : q.z) if (std::fabs(v) < 1e-30) v = 0; }
    // for the picture: the sound, the two copies, and of each copy its pitch (cents) and its delay (ms) now
    float rr[7] = {0, 0, 0, 0, 0, 0, 0}, w0 = 0, w1 = 0, w2 = 0; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 7; i++) o[i] = rr[i]; return 7; }
};

}  // namespace widen
}  // namespace al
