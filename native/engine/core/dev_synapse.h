// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Synapse ('snps') as an effect in a track's chain, task RV-E1 (19 Dec 2026): the track's sound (mono: the mean of L and R)
// through the Synapse core (native/instruments/synapse_dev.h, which explains the device; docs/synapse-engine.md). The output,
// wet and dry alike (the dry side of Mix stays left and right), is Device::latencyAt(rate) frames late (367 at 48 kHz): the page's fxLat sends the same number to delay
// compensation. Settings (the page's p): m (model id), in, s1..s4, width (%), noise, mix (%), level, gate.
// Thread rules: ready() (the loading thread) makes every built-in model's stream; a model chosen later (set(), which may
// arrive on the audio thread) is switched to by pointer, never loaded there. Display report: drRead, 64 numbers.
#pragma once
#include "device.h"
#include "kglide.h"
#include "../../instruments/synapse_dev.h"

namespace al {
namespace snpsdev {

struct Synapse : Processor {
    RenderContext& c;
    snps::Device d;
    std::string mName = "proxima";
    std::vector<float> dry[2]; size_t at = 0; double mix = 1; KGlide mixAt;
    explicit Synapse(RenderContext& cx) : c(cx) { d.prepare(cx.sampleRate); mixAt.rate(cx.sampleRate); for (auto& x : dry) x.assign((size_t)std::max(1, lookAhead()), 0.f); }
    void ready() override {
        d.preloadBuiltins();
        const JValue& m = p.at("m"); if (m.t == JValue::String && !m.s.empty()) mName = m.s;
        d.setModel(mName); readP();
    }
    void set(const JValue& np) override {
        Processor::set(np);
        const JValue& m = p.at("m");
        if (m.t == JValue::String && !m.s.empty() && m.s != mName) { mName = m.s; d.selectRT(mName); }
        readP();
    }
    double nn(const char* k, double def) const { const double v = p.nnNum(k, def); return std::isfinite(v) ? v : def; }
    void readP() {
        snps::Par q; q.in = nn("in", 0); q.s[0] = nn("s1", 0); q.s[1] = nn("s2", 0); q.s[2] = nn("s3", 0); q.s[3] = nn("s4", 0);
        q.width = nn("width", 100) / 100; q.noise = nn("noise", 0); mix = nn("mix", 100) / 100; q.level = nn("level", 0); q.gate = nn("gate", -100);
        d.setPar(q);
    }
    bool worklet() const override { return false; }   // its own rules: wakes on sound, sleeps after 1 s of silence
    int lookAhead() const override { return d.latencyAt(c.sampleRate); }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        float w[256];
        for (int i = 0; i < n; i += 256) {
            const int m = std::min(256, n - i);
            for (int j = 0; j < m; j++) w[j] = .5f * (L[i + j] + R[i + j]);
            d.run(w, w, m);
            for (int j = 0; j < m; j++) {
                const double k = mixAt.step(mix); float &l = dry[0][at], &r = dry[1][at]; const float a = l, b = r;
                l = L[i + j]; r = R[i + j]; if (++at >= dry[0].size()) at = 0;
                oL[i + j] = (float)(a + (w[j] - a) * k); oR[i + j] = (float)(b + (w[j] - b) * k);
            }
        }
    }
    void flushTiny() override {}
    int drRead(float* o, uint32_t& seq) const override { return d.drRead(o, seq); }
};

}  // namespace snpsdev
}  // namespace al
