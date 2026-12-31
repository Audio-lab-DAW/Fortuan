// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Frequency Shifter ('fshift'), written fresh 27 Dec 2026. Every partial moves by the same number of hertz: the sound and its copy a
// quarter turn behind (dsp/al_quadrature.h) are turned against each other, so one sideband is left, in the bass too. (The filter
// before it was 63 taps long and lost the quarter turn under 700 Hz: bass came out ring modulated.)
//
//   shift, dir     how far (Hz) and which way        lfoRate, lfoDepth   a slow swing of it (Hz)
//   mode           shift, ring (the plain product, both sidebands), both (shift with the product under it)
//   fb             the output into the input again, 0.67 ms later: repeats that climb or fall
//   mix, out
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "device.h"
#include "kglide.h"
#include "../../dsp/al_quadrature.h"

namespace al {
namespace mod {

struct FreqShift : Processor {
    static constexpr double TURN = 6.283185307179586;
    double sr, turn = 0, swing = 0;
    dsp::Quadrature quad; dsp::Quadrature::State st[2];
    std::vector<double> loop[2]; size_t at = 0; double last[2] = {};
    KGlide mix, fb, out; bool product = false;
    explicit FreqShift(RenderContext& c) : sr(c.sampleRate), quad(c.sampleRate) {
        for (auto& l : loop) l.assign((size_t)std::lround(sr * 32 / 48000), 0.0);
        for (KGlide* g : {&mix, &fb, &out}) g->rate(sr);
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const double mixT = p.nnNum("mix", 100) / 100, fbT = p.orNum("fb", 0) / 100, outT = std::pow(10, p.orNum("out", 0) / 20);
        const double rate = p.orNum("lfoRate", 0) / sr, depth = p.orNum("lfoDepth", 0), shift = p.orNum("shift", 0);
        const bool ring = p.is("mode", "ring"), both = p.is("mode", "both"); const double way = p.is("dir", "down") ? 1 : -1;
        if (ring != product) { product = ring; for (int k = 0; k < 2; k++) { st[k] = {}; last[k] = 0; std::fill(loop[k].begin(), loop[k].end(), 0.0); } }
        const float* in[2] = {L, R}; float* o[2] = {oL, oR};
        for (int i = 0; i < n; i++) {
            const double m = mix.step(mixT), f = fb.step(fbT), g = out.step(outT);
            swing += rate; swing -= std::floor(swing);
            turn += (shift + (depth != 0 ? std::sin(TURN * swing) * depth : 0)) / sr; turn -= std::floor(turn);
            const double c = std::cos(TURN * turn), s = std::sin(TURN * turn);
            for (int k = 0; k < 2; k++) {
                const double x = in[k][i]; double y;
                if (ring) y = (x + last[k] * f) * c;
                else {
                    double re, im; quad.tick(st[k], x + loop[k][at] * f, re, im);
                    y = re * c + way * im * s;
                    if (both) y = (y + re * c) * .7;
                }
                loop[k][at] = last[k] = y;
                o[k][i] = (float)((x + (y - x) * m) * g);
            }
            if (++at >= loop[0].size()) at = 0;
        }
    }
    void flushTiny() override {
        for (int k = 0; k < 2; k++) { quad.flushAll(st[k]); last[k] = dsp::flush(last[k]); for (double& v : loop[k]) v = dsp::flush(v); }
    }
};

}  // namespace mod
}  // namespace al
