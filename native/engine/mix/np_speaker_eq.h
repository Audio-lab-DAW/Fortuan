// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_roomsolve.h"
#include <array>
#include <atomic>

namespace al::np {

inline bool speakerCoherent(const room::Spot& spot) {
    return spot.ok() && spot.side.size() == 1 && spot.clear >= 18 &&
           spot.tickMatch >= 0.8 && std::fabs(spot.sway) <= 3 &&
           std::fabs(spot.lateMs - spot.tickLateMs) <= 15;
}

inline std::vector<room::Bell> fitSpeaker(const room::Spot& spot, double rate) {
    if (!speakerCoherent(spot) || spot.side[0].db.size() != room::kPoints ||
        spot.side[0].clean.size() != room::kPoints) return {};
    room::Options options;
    options.boost = 0;
    options.cut = 6;
    options.bass = 0;
    options.tilt = 0;
    options.align = false;
    options.from = 35;
    options.to = std::min(4000.0, room::topHz(rate) * 0.85);
    options.strength = 0.6;
    options.bells = 6;
    const auto fit = room::fit({spot}, options);
    std::vector<room::Bell> cuts;
    double left = 6;
    if (fit.ok) for (auto bell : fit.side[0].bells) {
        const double cut = std::min({left, 3.0, -bell.db});
        if (!(cut >= 0.1) || !std::isfinite(bell.hz) || !std::isfinite(bell.q)) continue;
        const int point = std::clamp((int)std::lround(room::pointOf(bell.hz)), 0, room::kPoints - 1);
        if (spot.side[0].clean[(size_t)point] < 18) continue;
        bell.db = -cut;
        cuts.push_back(bell);
        left -= cut;
    }
    return cuts;
}

template <size_t Outputs> class SpeakerEq {
public:
    static constexpr int Bells = 6;
    struct Curve {
        uint64_t owner = 0, revision = 0;
        int count = 0;
        std::array<dsp::Biquad, Bells> bell;
    };
    struct Plan {
        double rate = 0;
        uint64_t layout = 0;
        bool cuts = false;
        std::array<Curve, Outputs> out;
        int from = -1, to = -1;
        double hz = 0;
        dsp::Biquad low;
    };

    // One writer and one reader. A published slot belongs to neither until an exchange.
    void publish(const Plan& plan) {
        plans[write] = plan;
        write = pending.exchange(write | Dirty, std::memory_order_acq_rel) & ~Dirty;
    }

    template <class Row> void process(Row row, int n, double rate, uint64_t layout, bool bypass, float ceiling) {
        if (pending.load(std::memory_order_acquire) & Dirty)
            read = pending.exchange(read, std::memory_order_acq_rel) & ~Dirty;
        const Plan& p = plans[read];
        if (bypass || p.rate != rate || p.layout != layout) {
            if (running) { for (auto& f : filters) f = {}; bass = {}; running = false; }
            return;
        }
        if (!running && !p.cuts && p.from < 0) return;
        if (rate != stateRate) { for (auto& f : filters) f = {}; bass = {}; stateRate = rate; }
        running = false;
        const float step = (float)(1 / (0.25 * rate));
        if (bass.layout != layout) bass = {};
        const bool sameBass = bass.from == p.from && bass.to == p.to && bass.hz == p.hz;
        const bool retiring = !sameBass && bass.mix > 0;
        if (!sameBass && !retiring) bass = {p.from, p.to, p.hz, layout, 0, p.low};
        if (bass.from >= 0) {
            running = true;
            float* from = row(bass.from);
            float* to = row(bass.to);
            for (int i = 0; i < n; ++i) {
                bass.mix = std::clamp(bass.mix + (retiring ? -step : step), 0.f, 1.f);
                const float low = (float)bass.low.run(from[i]) * bass.mix * 0.5f;
                from[i] -= low;
                to[i] += low;
            }
            bass.low.flushState();
        }
        for (size_t c = 0; c < Outputs; ++c) {
            Filter& f = filters[c];
            const Curve& curve = p.out[c];
            if (f.now.owner != curve.owner) f = {};
            if (f.fade == 0 && (f.now.revision != curve.revision || f.now.owner != curve.owner)) {
                if (f.now.count || curve.count) { f.old = f.now; f.fade = 1; }
                f.now = curve;
            }
            const bool transfer = (int)c == bass.from || (int)c == bass.to;
            if (!f.now.count && !f.fade && !transfer) continue;
            running = true;
            float* x = row((int)c);
            for (int i = 0; i < n; ++i) {
                const double dry = x[i], wet = apply(f.now, dry);
                const double y = f.fade > 0 ? wet + (apply(f.old, dry) - wet) * f.fade : wet;
                x[i] = std::clamp((float)y, -ceiling, ceiling);
                f.fade = std::max(0.f, f.fade - step);
            }
            for (int i = 0; i < f.now.count; ++i) f.now.bell[(size_t)i].flushState();
            for (int i = 0; f.fade && i < f.old.count; ++i) f.old.bell[(size_t)i].flushState();
        }
    }

private:
    static double apply(Curve& curve, double x) {
        for (int i = 0; i < curve.count; ++i) x = curve.bell[(size_t)i].run(x);
        return x;
    }
    struct Filter { Curve now, old; float fade = 0; };
    struct Bass { int from = -1, to = -1; double hz = 0; uint64_t layout = 0; float mix = 0; dsp::Biquad low; };
    static constexpr int Dirty = 4;
    std::array<Plan, 3> plans;
    std::atomic<int> pending{1};
    int write = 2, read = 0;
    std::array<Filter, Outputs> filters;
    Bass bass;
    bool running = false;
    double stateRate = 0;
};

}  // namespace al::np
