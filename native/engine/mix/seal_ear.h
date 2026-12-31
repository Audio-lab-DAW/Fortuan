// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Sound seal's ear (dsp/al_seal.h): hung on a graph that renders offline, it takes the fingerprint of every point of the
// mixer in that one render. Never on the playing project. Each node's points are written by the thread that renders the node.
#pragma once
#include "../../dsp/al_seal.h"
#include "bus_graph.h"

namespace al {
struct SealEar : BusGraph::Measure {
    struct Node : Chain::Tap {
        seal::Taker in, out; std::vector<seal::Taker> slots; const bool* on = nullptr;
        void slot(size_t i, const float* L, const float* R, int n) override { if (*on && i < slots.size()) slots[i].take(L, R, n); }
    };
    std::vector<std::unique_ptr<Node>> nodes; bool on = true;   // on = false: the delay compensation's lead, not taken
    SealEar(BusGraph& g, uint64_t frames) {
        for (auto& nd : g.nodes) nodes.push_back(make(nd.id, nd.chain.get(), nd.slotIds, frames));
        nodes.push_back(make("@master", g.masterChain.get(), {}, frames));
        g.measure = this;
    }
    void in(int i, const float* L, const float* R, int n) override { if (on) nodes[(size_t)i]->in.take(L, R, n); }
    void pre(int, const float*, const float*, int) override {}
    void quantum(BusGraph& g, const float* L, const float* R, int n) {
        for (size_t i = 0; i < g.nodes.size(); i++) nodes[i]->out.take(g.nodes[i].oL.data(), g.nodes[i].oR.data(), n);
        nodes.back()->out.take(L, R, n);
    }
    // the points in the order of the signal (g.topo): the first one that differs is where it begins
    void finish(BusGraph& g, seal::Seal& s) {
        auto put = [&](Node& n, bool master) {
            if (!master) s.points.push_back(std::move(n.in.finish()));
            for (auto& t : n.slots) s.points.push_back(std::move(t.finish()));
            s.points.push_back(std::move(n.out.finish()));
        };
        for (int i : g.topo) put(*nodes[(size_t)i], false);
        put(*nodes.back(), true);
    }
private:
    std::unique_ptr<Node> make(const std::string& track, Chain* c, const std::vector<std::string>& ids, uint64_t frames) {
        std::unique_ptr<Node> n(new Node()); n->on = &on;
        auto name = [&](seal::Taker& t, const std::string& id, const std::string& type) { t.reset(frames); t.p.track = track; t.p.id = id; t.p.type = type; };
        name(n->in, "", "in"); name(n->out, "", "out");
        if (c) { n->slots.resize(c->size()); for (size_t k = 0; k < c->size(); k++) name(n->slots[k], k < ids.size() ? ids[k] : "", c->slot(k).type); c->tap = n.get(); }
        return n;
    }
};
}  // namespace al
