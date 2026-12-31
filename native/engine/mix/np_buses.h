// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A track or group to speakers of its own (docs/native-ui/speaker-setups.md, stage 2). Up to four stereo buses beside the master:
// a track that is given one leaves the master's sum (mix/bus_graph.h: BusNode::spk, BusGraph::spkQ) and travels beside left and right
// to the cards, sample for sample in time with them, where each speaker takes its share of each bus (mix/np_cards.h).
//
//   {"cmd":"speakerroutes","list":"[{\"track\":id,\"bus\":0..3},...]"}: up to 32; an empty list: everything into the master again.
//     Answers each track's state: "routed", "in a group" (only what feeds the master itself can go: route its group) or "not in the song".
//   A speaker's share of a bus: "buses":[{"b":0..3,"l":-1..1,"r":-1..1}] in {"cmd":"speakers"}.
//
// A bus goes past the master's devices, the meters, the listening stage and room correction; it has the master's volume and the
// output's level. A bus none of whose speakers plays (unplugged, no speakers set) goes back into left and right, so its track is
// still heard. Never in an export.
#pragma once
#include "bus_graph.h"
#include "np_link.h"
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace al {
namespace np {

struct Buses {
    explicit Buses(bool copy_ = false) : copy(copy_) {}
    const bool copy;                                                // true: the tracks stay in the master and a copy goes over the network (BusGraph::tapQ)
    static constexpr int N = BusGraph::SPKB, CH = 2 * N, MOSTQ = 8192, CAP = 16384, ROUTES = 32, IDLEN = 96;
    struct Want { std::string track; int bus = 0; };

    // ---- the command thread
    void set(const std::vector<Want>& v) {
        std::lock_guard<std::mutex> g(m); routes = v;
        if (!ready.load()) { for (auto& q : quantum) q.assign((size_t)MOSTQ, 0.f); for (auto& o : out) o.assign((size_t)CAP, 0.f); ready.store(true, std::memory_order_release); }
        gen.fetch_add(1, std::memory_order_acq_rel);                // odd: being written
        for (size_t i = 0; i < (size_t)ROUTES; i++) { const bool is = i < v.size(); std::memset(tab[i].id, 0, IDLEN); if (is) std::strncpy(tab[i].id, v[i].track.c_str(), IDLEN - 1); tab[i].bus.store(is ? v[i].bus : -1, std::memory_order_relaxed); }
        count.store((int)std::min(v.size(), (size_t)ROUTES), std::memory_order_relaxed);
        gen.fetch_add(1, std::memory_order_acq_rel);
    }
    std::mutex m; std::vector<Want> routes;                         // m: the list as it was asked for

    // ---- the device's thread
    // before the song is rendered for this callback: the graph gets its buses (g may be null)
    void begin(BusGraph* g, uint64_t which, int frames) {
        live = false; n = frames;
        if (!ready.load(std::memory_order_acquire)) return;
        const uint32_t q = gen.load(std::memory_order_acquire);
        if (g && !(q & 1) && (g != seenG || which != seenWhich || q != seenGen)) {   // another song, another list: which node goes where
            any = false;
            for (auto& nd : g->nodes) {
                int b = -1; const int c = count.load(std::memory_order_relaxed);
                for (int i = 0; i < c && b < 0; i++) if (std::strncmp(tab[i].id, nd.id.c_str(), IDLEN) == 0) b = tab[i].bus.load(std::memory_order_relaxed);
                (copy ? nd.tap : nd.spk) = (int8_t)b; any = any || b >= 0;
            }
            if (gen.load(std::memory_order_acquire) == q) { seenG = g; seenWhich = which; seenGen = q; }   // (written meanwhile: once more at the next callback)
        }
        if (!any && !was) return;                                   // was: the last callback's sound may still be on its way out
        if (frames > CAP) return;
        for (auto& o : out) std::memset(o.data(), 0, sizeof(float) * (size_t)frames);
        live = true; was = any;
        if (g && any && g->quantum <= MOSTQ) for (int c = 0; c < CH; c++) (copy ? g->tapQ : g->spkQ)[c] = quantum[c].data();
        else for (auto& v : quantum) std::memset(v.data(), 0, sizeof(float) * (size_t)MOSTQ);
    }
    void end(BusGraph* g) { if (g) for (int c = 0; c < CH; c++) (copy ? g->tapQ : g->spkQ)[c] = nullptr; }
    // sample i of the callback is sample q of the quantum in hand, this much of it
    void put(int i, int q, float gain) { if (live && q < MOSTQ) for (int c = 0; c < CH; c++) out[c][(size_t)i] = quantum[c][(size_t)q] * gain; }
    // Ableton Link made `made` samples for a callback of `want` (np_link.h)
    void slip(int made, int want, float* tmp) { if (live && made != want) for (auto& o : out) { al::link::slip(o.data(), made, tmp, want); std::copy(tmp, tmp + want, o.data()); } n = want; }
    // after everything else: at the output's level, nothing past full scale. The channels, or null when no bus is in use
    float* const* done(float level) {
        if (!live) { lvl = level; return nullptr; }
        for (int c = 0; c < CH; c++) {
            float* o = out[c].data();
            for (int i = 0; i < n; i++) { const float x = o[i] * (lvl + (level - lvl) * (float)(i + 1) / (float)n); o[i] = !std::isfinite(x) ? 0.f : x > 1.f ? 1.f : x < -1.f ? -1.f : x; }
            ptr[c] = o;
        }
        lvl = level; return ptr;
    }
    std::atomic<bool> ready{false};

private:
    struct Row { char id[IDLEN] = {}; std::atomic<int> bus{-1}; };
    Row tab[ROUTES]; std::atomic<int> count{0}; std::atomic<uint32_t> gen{0};
    std::vector<float> quantum[CH], out[CH]; float* ptr[CH] = {};
    BusGraph* seenG = nullptr; uint64_t seenWhich = 0; uint32_t seenGen = 0; bool any = false, was = false, live = false; int n = 0; float lvl = 1;
};

}  // namespace np
}  // namespace al
