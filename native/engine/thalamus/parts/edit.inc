// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// 421Thalamus (libthalamus), part of thalamus/engine.cpp: included by scene.inc, not compiled alone.
// ---- task W2-C (22 Dec 2026): the song after an edit. The app hands over the whole scene in memory (no file, no text), sharing
// the tracks that did not change with the one before; what differs decides the way, the cheapest one that does it:
//   none    nothing the engine plays differs;
//   values  levels, pans, sends and knobs' numbers: live values, as the 'params' command;
//   clips   a track's notes or audio clips (and values): swapped by the audio threads, as the 'clips' command;
//   part    a track, a device or a connection came, went or moved: a new graph in which everything the edit did not touch is a
//           stand-in, then the swap (loadDoc) puts the playing instruments and devices in their place;
//   whole   another song, another tempo or rate: loadDoc from the start.
// In the first three no audio thread stops. Values that came by 'params' or 'pv' since the last scene (E.dirty) are not in that
// scene, so those tracks get all their values again.
// the changes of one device list as live values; false: another list (or, stopped, a device with other numbers: it is made again)
static bool editFx(const JValue& was, const JValue& now, const std::vector<int>& map, Chain* ch, int node, bool all, bool live, std::vector<Eng::ParMsg>& q, std::vector<ChainSlot*>& at) {
    const size_t n = now.a.size();
    if (was.t != now.t || was.a.size() != n || map.size() != n || !ch) return n == 0 && was.a.empty();
    for (size_t i = 0; i < n; i++) {
        const JValue& a = was.a[i]; const JValue& b = now.a[i]; const bool eq = sameValue(a, b);
        if (eq && !all) continue;
        const std::string sig = sceneDevSig(b);
        if (sig.empty()) { if (!eq) return false; continue; }
        if (!eq && sceneDevSig(a) != sig) return false;
        const bool ga = a["gate"].t == JValue::Number, gb = b["gate"].t == JValue::Number;
        if (ga != gb) return false;   // a switch comes or goes: its memory is made with the graph
        if (map[i] < 0 || map[i] >= (int)ch->size()) { if (!eq) return false; continue; }
        if (!live) return false;
        Eng::ParMsg m; m.node = node; m.kind = PK_FX; m.slot = map[i]; m.p = Chain::withDefaults(b["type"].str(), b["p"]);
        if (m.p.t != JValue::Object) return false;
        if (gb) m.p.o.emplace_back("@on", b["gate"]);
        q.push_back(std::move(m)); at.push_back(&ch->slot((size_t)map[i]));
    }
    return true;
}
static std::string applyScene(const SceneDoc& d, bool fresh) {
    BusGraph* g = E.graph; const SceneDoc was = E.doc;
    std::vector<uint8_t> marks; { std::lock_guard<std::mutex> l(valM); marks = E.dirty; }   // what comes from now on is newer than this scene: valsNewer has it
    const auto t0 = std::chrono::steady_clock::now();
    auto first = [&]() { E.edits[3]++; return loadDoc(d, SC_LOAD); };
    if (fresh || !g || !was.head || E.source.load() != 4 || (E.rate.load() > 0 && g->sr != E.rate.load()) || was.dir != d.dir || marks.size() != g->nodes.size() + 1) return first();
    bool graph = false;
    {   // everything around the nodes
        auto known = [](const std::string& k) { return k == "nodes" || k == "inputs" || k == "master" || k == "masterFx"; };
        auto soft = [](const std::string& k) { return k == "masterBmono" || k == "nudgeLeadUs" || k == "sigs"; };
        for (const JValue* x : {was.head.get(), d.head.get()}) for (auto& kv : x->o) {
            if (known(kv.first)) continue;
            const JValue *a = was.head->get(kv.first), *b = d.head->get(kv.first);
            if (a && b && sameValue(*a, *b)) continue;
            if (!soft(kv.first)) return first();
            graph = true;
        }
    }
    const JValue& H = *d.head; const JValue& H0 = *was.head;
    const bool live = E.playing.load();
    const size_t N = d.nodes.size();
    std::vector<uint8_t> same(N, 0), clips(N, 0), devDirty(marks.size(), 0);
    for (size_t i = 0; i < marks.size(); i++) devDirty[i] = marks[i] & DT_DEV;
    std::unordered_map<std::string, size_t> at; for (size_t i = 0; i < was.nodes.size(); i++) at[(*was.nodes[i])["id"].str()] = i;
    if (N != was.nodes.size() || N != g->nodes.size()) graph = true;
    std::vector<Eng::ParMsg> q; std::vector<ChainSlot*> slots; std::vector<std::unique_ptr<Eng::ClipSwap>> swaps;
    auto num = [&](int node, int kind, double v, int slot = -1) { Eng::ParMsg m; m.node = node; m.kind = kind; m.v = v; m.slot = slot; q.push_back(std::move(m)); };
    for (size_t i = 0; i < N; i++) {
        const JValue& b = *d.nodes[i]; const auto it = at.find(b["id"].str());
        if (it == at.end()) { graph = true; continue; }
        const JValue& a = *was.nodes[it->second];
        if (it->second != i || g->nodes.size() <= i || g->nodes[i].id != b["id"].str()) graph = true;
        same[i] = clips[i] = sameValue(a, b) ? 1 : 0;
        const uint8_t dt = graph ? 0 : marks[i];
        if (same[i] && !dt) continue;
        if (!clips[i]) clips[i] = sameValue(a["clips"], b["clips"]) && sameValue(a["aclips"], b["aclips"]) && sameValue(a["slide"], b["slide"]) ? 1 : 0;
        if (graph) continue;
        for (const JValue* x : {&a, &b}) for (auto& kv : x->o) {
            const std::string& k = kv.first;
            if (k == "vol" || k == "pan" || k == "panl" || k == "panr" || k == "hush" || k == "fx" || k == "inst" || k == "clips" || k == "aclips") continue;
            if (!sameValue(a[k], b[k])) graph = true;
        }
        if (graph) continue;
        BusNode& nd = g->nodes[i];
        if ((dt & DT_MIX) || !sameValue(a["vol"], b["vol"])) num((int)i, PK_VOL, b["vol"].num(1));
        if ((dt & DT_MIX) || !sameValue(a["pan"], b["pan"])) num((int)i, PK_PAN, std::max(-1.0, std::min(1.0, b["pan"].num(0))));
        if ((dt & DT_MIX) || !sameValue(a["panl"], b["panl"])) num((int)i, PK_PANL, b["panl"].num(-1));   // not there: the split is off
        if ((dt & DT_MIX) || !sameValue(a["panr"], b["panr"])) num((int)i, PK_PANR, b["panr"].num(1));
        if ((dt & DT_MIX) || !sameValue(a["hush"], b["hush"])) num((int)i, PK_HUSH, b["hush"].b ? 1 : 0);
        if (!editFx(a["fx"], b["fx"], nd.fxMap, nd.chain.get(), (int)i, dt & DT_DEV, live, q, slots)) { graph = true; continue; }
        const JValue &ia = a["inst"], &ib = b["inst"]; const bool iq = sameValue(ia, ib);
        if (!iq || (dt & DT_DEV)) {
            std::string sa, sb; if (!iq) { instCfgSig(ia, sa); instCfgSig(ib, sb); }
            const bool plug = ib["preset"].str() == "vst3";
            if (sa != sb || !sameValue(ia["byp"], ib["byp"]) || (!iq && (plug || !nd.inst))) { graph = true; continue; }
            if (nd.inst && !plug) {
                if (!live) { graph = true; continue; }
                Eng::ParMsg m; m.node = (int)i; m.kind = PK_INST; m.p = stInstDiff(ia, ib, dt & DT_DEV);
                if (!m.p.o.empty()) q.push_back(std::move(m));
            }
        }
        if (!clips[i]) {
            std::unique_ptr<Eng::ClipSwap> c(new Eng::ClipSwap());
            if (!clipsRead(g, (int)i, b, d.dir, *c).empty()) { graph = true; continue; }
            swaps.push_back(std::move(c));
        }
    }
    if (!graph && !sameValue(H0["inputs"], H["inputs"])) {   // the same connections at other levels, or another routing
        const JValue &A = H0["inputs"], &B = H["inputs"];
        if (A.o.size() != B.o.size()) graph = true;
        for (size_t k = 0; k < B.o.size() && !graph; k++) {
            const auto &ka = A.o[k], &kb = B.o[k];
            if (ka.first != kb.first || ka.second.a.size() != kb.second.a.size()) { graph = true; break; }
            for (size_t c = 0; c < kb.second.a.size() && !graph; c++) {
                const JValue &x = ka.second.a[c], &y = kb.second.a[c];
                if (sameValue(x, y)) continue;
                if (x.o.size() != y.o.size()) { graph = true; break; }
                for (size_t f = 0; f < y.o.size(); f++) if (x.o[f].first != y.o[f].first || (y.o[f].first != "send" && !sameValue(x.o[f].second, y.o[f].second))) graph = true;
                const int t = g->find(kb.first), s = sendSlot(g, t, y["from"].str());
                if (graph || s < 0 || y["send"].t != JValue::Number || y["dev"].t != JValue::Undefined) { graph = true; break; }
                num(t, PK_SEND, std::max(0.0, std::min(4.0, y["send"].n)), s);
            }
        }
    }
    if (!graph) for (auto& kv : H["inputs"].o) {   // levels moved by 'params' since the last scene
        const int t = g->find(kv.first); if (t < 0 || !(marks[(size_t)t] & DT_MIX)) continue;
        for (auto& c : kv.second.a) { const int s = c["send"].t == JValue::Number ? sendSlot(g, t, c["from"].str()) : -1; if (s >= 0) num(t, PK_SEND, std::max(0.0, std::min(4.0, c["send"].n)), s); }
    }
    if (!graph) {
        const uint8_t dt = marks.back();
        if ((dt & DT_MIX) || !sameValue(H0["master"], H["master"])) num(-2, PK_MASTER, H["master"].num(1));
        if (!editFx(H0["masterFx"], H["masterFx"], g->masterFxMap, g->masterChain.get(), -2, dt & DT_DEV, live, q, slots)) graph = true;
    }
    if (graph) { E.edits[2]++; { std::lock_guard<std::mutex> l(valM); E.dirty = devDirty; } return loadDoc(d, SC_EDIT, same, clips); }
    bounceYield();   // task W1-E: a background measurement of the song as it was stops
    size_t sl = 0; for (auto& m : q) if (m.kind == PK_FX) { JValue& to = slots[sl++]->params; to = m.p; if (!to.o.empty() && to.o.back().first == "@on") to.o.pop_back(); }   // what the device is set to now (build data: no audio thread reads it)
    for (size_t i = 0; i < N; i++) g->nodes[i].src = d.nodes[i];
    const size_t nq = q.size(), ns = swaps.size();
    {   // in one hand-over: this scene's values and then the newer ones from the hand
        std::lock_guard<std::mutex> l(valM); std::vector<Eng::ParMsg> mine; valsNewer(g, mine);
        std::fill(E.dirty.begin(), E.dirty.end(), (uint8_t)0);
        for (auto& m : mine) { dirtyMarkIn(m.node, m.kind, m.slot); q.push_back(std::move(m)); }
        if (!q.empty()) parSend(q, 0);
    }
    for (auto& c : swaps) clipsQueue(std::move(c));
    if (!swaps.empty()) memStays();
    E.doc = d;
    dtlNow();
    if (nq || ns) E.edits[ns ? 1 : 0]++;
    return std::string("\"ok\":true,\"way\":\"") + (ns ? "clips" : nq ? "values" : "none") + "\",\"nodes\":" + std::to_string(N) + ",\"rate\":" + jnum(g->sr) + ",\"latencyFrames\":" + std::to_string(g->sourceDelay()) +
           ",\"values\":" + std::to_string(nq) + ",\"tracks\":" + std::to_string(ns) + ",\"loadMs\":" + jnum(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()) + ",\"skipped\":" + E.skippedText;
}
// ---- end task W2-C ----
