// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// 421Thalamus (libthalamus), part of thalamus/engine.cpp: included there in order, not compiled alone.
// Dials straight to the sound (31 Dec 2026). Before, a moved dial waited in the app's queue behind whatever the command thread was
// doing: up to 190 ms while a heavy song was made anew. Now the thread that moves it puts it into the sound itself.
//   - Every value has a slot, found by name (track, device, knob), with the stamp of its newest value and the song it is about.
//   - valsNow finds its place in the graph that plays and hands it to the audio threads (parSend), under valM only: the command
//     thread holds that for a swap, never while it loads.
//   - A scene says up to which stamp it has the values itself (valPlan). When it takes over, every slot newer than that goes in with
//     it, in the same hand-over (valsNewer): the new song never sounds with a dial's older value. The others are done.
//   - An older value that arrives late (a list that waited in a queue) never undoes a newer one: the newest is sent again instead.
//   - The own value of a knob that modulators move (setBase) has a slot too; the lists of lanes (setAuto) say what they have.
struct ValSlots {
    struct Slot { JValue v; uint64_t stamp = 0; uint32_t song = 0; std::string n, k, d, from, key; int i = -1; bool base = false, places = true; };
    std::map<std::string, Slot> at;   // in the order of the names: a device's knobs stand together
    uint32_t song = 0;                // the song that plays
    uint32_t next = 0; uint64_t upto = UINT64_MAX;   // command thread: the scene that is on its way
};
static ValSlots VS;   // valM
static void valPlan(uint32_t song, uint64_t upto) { VS.next = song; VS.upto = upto; }   // command thread, before a scene
static std::string valName(const ValSlots::Slot& s) {
    const char S = '\x1f'; std::string o(1, s.base ? 'b' : 'v');
    for (const std::string* p : {&s.n, &s.k}) { o += S; o += *p; }
    o += S; if (s.k == "send") o += s.from; else if (s.k == "fx") o += s.d.empty() ? "#" + std::to_string(s.i) : s.d;
    o += S; o += s.key; return o;
}
static ValSlots::Slot valOf(const JValue& e, uint64_t stamp, uint32_t song, bool places) {
    ValSlots::Slot s; s.n = e["n"].str(); s.k = e["k"].str(); s.stamp = stamp; s.song = song;
    if (s.k == "fx") { s.d = e["d"].str(); s.i = (int)e["i"].num(-1); s.places = places || !s.d.empty(); }
    if (s.k == "send") s.from = e["from"].str();
    return s;
}
// puts s into its slot unless a newer value is there; the slot
static const ValSlots::Slot& valKeep(ValSlots::Slot&& s) {
    ValSlots::Slot& at = VS.at[valName(s)];
    if (s.stamp >= at.stamp) at = std::move(s);
    return at;
}
static int valsNow(const std::vector<JValue>& list, uint64_t stamp, uint32_t song, bool places) {
    std::lock_guard<std::mutex> l(valM);
    BusGraph* g = song == VS.song ? E.graph : nullptr; std::vector<Eng::ParMsg> q;
    for (const JValue& e : list) {
        ValSlots::Slot s = valOf(e, stamp, song, places); const bool set = e["p"].t == JValue::Object; const bool here = g && s.places;
        Eng::ParMsg m; std::string what; bool ok = here && parPlace(g, s.n, s.k, s.d, s.i, s.from, set, m, what);
        if (set) {
            m.p.t = JValue::Object;
            for (auto& kv : e["p"].o) { ValSlots::Slot x = s; x.key = kv.first; x.v = kv.second; const ValSlots::Slot& now = valKeep(std::move(x)); if (ok) m.p.o.emplace_back(kv.first, now.v); }
        } else { s.v = e["v"]; const ValSlots::Slot& now = valKeep(std::move(s)); ok = ok && parNumber(m.kind, now.v, m.v); }
        if (ok) q.push_back(std::move(m));
    }
    for (auto& m : q) dirtyMarkIn(m.node, m.kind, m.slot);
    const int n = (int)q.size(); if (n) parSend(q, 0);
    return n;
}
// valM held, a scene takes over (valPlan): the slots it has are done, the newer ones as messages for its graph
static void valsNewer(const BusGraph* g, std::vector<Eng::ParMsg>& q) {
    const uint32_t was = VS.song; VS.song = VS.next;
    const ValSlots::Slot* last = nullptr;
    for (auto it = VS.at.begin(); it != VS.at.end();) {
        ValSlots::Slot& s = it->second;
        if (s.song != VS.song) { if (s.song == was || s.song < VS.song) it = VS.at.erase(it); else ++it; continue; }   // (one for a song that is still to come stays)
        if (s.base) { ++it; continue; }
        if (s.stamp <= VS.upto) { it = VS.at.erase(it); continue; }
        s.places = true;   // the scene that its place is about is here now
        const bool set = !s.key.empty();
        if (set && last && !q.empty() && last->n == s.n && last->k == s.k && last->d == s.d && last->i == s.i) { q.back().p.o.emplace_back(s.key, s.v); ++it; continue; }
        Eng::ParMsg m; std::string what; last = nullptr;
        if (parPlace(g, s.n, s.k, s.d, s.i, s.from, set, m, what)) {
            if (set) { m.p.t = JValue::Object; m.p.o.emplace_back(s.key, s.v); q.push_back(std::move(m)); last = &s; }
            else if (parNumber(m.kind, s.v, m.v)) q.push_back(std::move(m));
        }
        ++it;
    }
}
static void valHand(Eng::AutoSet* S, int lane, const JValue& v) { const double b = v.num(NAN); if (lane >= 0 && std::isfinite(b)) S->ls[(size_t)lane].hand.store(std::max(0.0, std::min(1.0, b))); }
static void valBase(const JValue& e, uint64_t stamp, uint32_t song, bool places) {
    std::lock_guard<std::mutex> l(valM);
    ValSlots::Slot s = valOf(e, stamp, song, places); s.base = true; s.key = e["key"].str(); s.v = e["b"];
    const ValSlots::Slot& x = valKeep(std::move(s));
    Eng::AutoSet* S = E.mgLast; const BusGraph* g = E.graph;
    if (!S || !g || S->g != g || song != VS.song || !x.places) return;
    const int i = mgLaneOf(S, g, x.n, x.k, x.d, x.i, x.from, x.key); if (i < 0) return;
    const ModGraph::Lane& L = S->lanes[(size_t)i];
    if (L.node >= 0 && (L.kind == PK_FX || L.kind == PK_INST)) { std::vector<Eng::ParMsg> q(1); q[0].node = L.node; q[0].kind = PK_WAKE; parSend(q, 0); }   // a track that plays from its recording plays itself again
    dtlMoved(L.node, L.kind, L.slot);   // Detail behind it: its render was made with the old value
    valHand(S, i, x.v);
}
// valM held: a new set of lanes. The bases it was made with (up to that stamp) are done, the newer ones go into it
static void valBases(Eng::AutoSet* S, uint64_t upto) {
    for (auto it = VS.at.begin(); it != VS.at.end();) {
        const ValSlots::Slot& s = it->second;
        if (!s.base || s.song != VS.song) { ++it; continue; }
        if (s.stamp <= upto) { it = VS.at.erase(it); continue; }
        if (S && E.graph && S->g == E.graph) valHand(S, mgLaneOf(S, E.graph, s.n, s.k, s.d, s.i, s.from, s.key), s.v);
        ++it;
    }
}
// valM held: the values that the last scene does not have, for Detail (parts/detail.inc): what it recorded is without them
static void valsMoved() {
    for (auto& kv : VS.at) { const ValSlots::Slot& s = kv.second; Eng::ParMsg m; std::string what;
        if (!s.base && s.song == VS.song && s.places && parPlace(E.graph, s.n, s.k, s.d, s.i, s.from, !s.key.empty(), m, what)) dtlMoved(m.node, m.kind, m.slot); }
}
