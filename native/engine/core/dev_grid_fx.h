// The Grid as an effect ('grfx'): a producer's own effect, patched from the Grid's modules (instruments/grid_fx.h).
// The patch is built when the device is made (a change of modules or cables makes a new device); knobs glide while it plays.
// "mix" 0..100 against the dry sound.
#pragma once
#include <algorithm>
#include <memory>
#include <string>
#include "../../instruments/grid_fx.h"
#include "device.h"

namespace al {
namespace gridfx {

struct GridFxDevice : Processor {
    std::unique_ptr<inst::GridEffect> g = inst::makeGridEffect();
    double sr, mix = 1, to = 1, step;
    int lastPv = -1;
    float dl[1024], dr[1024];
    RenderContext& ctx;
    explicit GridFxDevice(RenderContext& c) : ctx(c), sr(c.sampleRate), step(1.0 / (.01 * c.sampleRate)) {}
    void apply() {
        to = std::max(0.0, std::min(100.0, p.nnNum("mix", 100))) / 100;
        for (const auto& kv : p.v.o)
            if (kv.first.size() > 2 && kv.first[0] == 'g' && kv.first[1] >= '0' && kv.first[1] <= '9' && kv.second.t == JValue::Number) g->knob(kv.first, kv.second.n);
    }
    void ready() override {
        g->load(p.v, sr, &ctx);
        apply(); mix = to; lastPv = pv;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (lastPv != pv) { apply(); lastPv = pv; }
        for (int at = 0; at < n; at += 1024) {
            const int k = std::min(1024, n - at);
            std::copy(L + at, L + at + k, dl);
            std::copy((R ? R : L) + at, (R ? R : L) + at + k, dr);
            g->render(dl, dr, oL + at, oR + at, k);
            for (int i = 0; i < k; i++) {
                if (mix != to) mix = mix < to ? std::min(to, mix + step) : std::max(to, mix - step);
                if (mix < 1) {
                    oL[at + i] = (float)(dl[i] + (oL[at + i] - dl[i]) * mix);
                    oR[at + i] = (float)(dr[i] + (oR[at + i] - dr[i]) * mix);
                }
            }
        }
    }
    void giveRuns(const std::vector<Run>& runs) override { for (size_t i = 0; i < runs.size(); i++) if (runs[i].l) g->sound(i, runs[i].l, runs[i].r); }   // one for each module
    void flushTiny() override {}
    int addedLatency() const override { return g->latency(); }
    int maxAddedLatency() const override { return g->latency(); }
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return 8; }
};

}  // namespace gridfx
}  // namespace al
