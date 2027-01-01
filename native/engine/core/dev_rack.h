// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Rack (task NGP8, 21 Dec 2026): the page's Rack device (FT-F33, type "ftrack") inside 421Thalamus. The web app played a rack by
// splitting the track into group nodes in the scene (ftF33NbSplit); the native app sends the rack as one device and the engine
// runs its chains side by side here.
//
// Settings (the page's p): ch = [{id, n, g (dB), pan (-1..1), m (mute), s (solo), fx: [{id, type, on, p}]}], out (dB, the rack's
// output), m1..m4 (macros, 0..100), mm = [{d (device id), k (knob), m (macro 1..4), lo, hi (0..1 of the knob's range),
// s: [min, max, log] (the knob's range, added by the app from the device catalog)}], back (0..100 %, how much of the chains' sum
// goes into them again), after (5..500 ms, how much later), split ("", two, three, ms, lr, hits: rack_split.h), x1, x2 (its
// crossovers, Hz), sens (0..100), len (ms). With a split a chain hears one part, named by its own "to" ("1".."3", "all"; missing: the
// chains take the parts in turn), and a part that no chain hears goes past them untouched, so nothing goes missing.
//
// Each chain hears the rack's input, runs its devices in series, then its gain (g dB x out dB) and pan; the chains are summed.
// With a soloed chain only soloed chains play; otherwise every chain that is not muted. A rack with no chains passes its input
// at the output gain. Plug-ins, the Ducker, MIDI devices and racks inside racks are left out (the page's ftF33Ok).
//
// Live changes: a message that keeps the rack's shape (the same chains with the same devices, on or off) is applied at once:
// gains, pans, mutes, solos, the macros and every device's knobs. A change of shape (a device or chain added, removed or
// moved) changes the track's scene signature, so the app reloads the track and the rack is built again.
#pragma once
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "shelf.h"
#include "graph.h"
#include "delay_ring.h"
#include "rack_split.h"
#include "dev_midifx.h"
#include "../../dsp/al_dsp.h"
#include "../../dsp/al_mix.h"

namespace al {
namespace rack {

inline bool deviceOk(const std::string& t) {
    if (t.empty() || t == "ftrack" || t == "serp" || t == "vst3" || t == "duck") return false;   // serp: the Serpent holds effects itself
    if (t == "chord" || t == "sing" || midi::isNoteDevice(t)) return false;
    return deviceRegistry().count(t) != 0;
}
inline float dbGain(double v) { return !std::isfinite(v) || v <= -60 ? 0.f : (float)std::pow(10.0, v / 20.0); }
inline double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// The value a macro gives a knob (the page's ftF33MapVal): lo..hi of the knob's range at the macro's place, through its scale.
inline bool macroValue(const JValue& rp, const JValue& q, double& out) {
    const JValue& s = q["s"];
    if (s.t != JValue::Array || s.a.size() < 2) return false;
    const double a = s.a[0].num(NAN), b = s.a[1].num(NAN);
    const bool lg = s.a.size() > 2 && Params::truthy(s.a[2]);
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    const int m = (int)q["m"].num(0);
    if (m < 1 || m > 4) return false;
    const double mv = clamp01(Params::toNumber(rp["m" + std::to_string(m)]) / 100.0);
    const double lo = q["lo"].num(0), hi = q["hi"].num(0);
    const double t = clamp01(lo + (hi - lo) * (std::isfinite(mv) ? mv : 0));
    out = lg && a > 0 && b > 0 ? a * std::pow(b / a, t) : a + (b - a) * t;
    return std::isfinite(out);
}

// A chain device's settings with the macros mapped onto it (ftF33Eff)
inline JValue effective(const JValue& rp, const JValue& dev) {
    JValue p = dev["p"];
    if (p.t != JValue::Object) { p = JValue(); p.t = JValue::Object; }
    Chain::harmonyDefaults(dev["type"].str(), p);
    const JValue& mm = rp["mm"];
    if (mm.t != JValue::Array) return p;
    const std::string id = dev["id"].t == JValue::String ? dev["id"].s : std::string();
    for (const JValue& q : mm.a) {
        if (q.t != JValue::Object || id.empty() || q["d"].str() != id) continue;
        const std::string k = q["k"].str();
        for (auto& kv : p.o) {
            if (kv.first != k || kv.second.t != JValue::Number) continue;
            double v; if (macroValue(rp, q, v)) kv.second.n = v;
        }
    }
    return p;
}

// The rack's shape: chains and their playing devices, by id and type (on/off counts: an off device is not built)
inline std::string shape(const JValue& rp) {
    std::string o = std::to_string((int)Split::of(rp["split"].str()));
    const JValue& ch = rp["ch"];
    if (ch.t != JValue::Array) return o;
    for (auto& c : ch.a) {
        o += '[';
        if (c.t == JValue::Object && c["fx"].t == JValue::Array)
            for (auto& d : c["fx"].a) {
                if (d.t != JValue::Object) continue;
                const bool on = !(d["on"].t == JValue::Bool && !d["on"].b);
                if (!on || !deviceOk(d["type"].str())) continue;
                o += d["id"].str() + ':' + d["type"].str() + ',';
            }
        o += ']';
    }
    return o;
}

// The way from the chains' sum back to their start. What goes round is never louder than what was played into the rack: that level
// is kept while the sound is there and sinks slowly after it, so a rack that adds level sings on and then dies away.
struct BackIn {
    std::vector<float> L, R; size_t mask = 0; long long now = 0;
    double sr = 48000, amt = 0, amtTo = 0, late = 0, next = 0, fade = 1, step = 0;   // late: the time heard, next: the one it fades to
    static constexpr int kPiece = 128;
    double topAt[kPiece] = {}, born = 0;   // the level at each frame of this piece; what goes round fades in when the way back opens
    double top = 0, peak = 0, g = 1, loL = 0, loR = 0, cAmt = 0, cG = 0, cLow = 0, fallTop = 0, fallPeak = 0; bool runs = false;
    void make(double rate) {
        sr = rate; size_t z = 1; while (z < (size_t)(sr * .52) + 64) z <<= 1;
        L.assign(z, 0.f); R.assign(z, 0.f); mask = z - 1; step = 1 / (.02 * sr);
        cAmt = 1 - std::exp(-1 / (.015 * sr)); cG = 1 - std::exp(-1 / (.001 * sr)); cLow = 1 - std::exp(-dsp::kTau * 25 / sr);
        fallTop = std::exp(-1 / (3 * sr)); fallPeak = std::exp(-1 / (.12 * sr));
    }
    void want(double pct, double ms) {
        const bool fresh = !runs; amtTo = dsp::clampd(pct, 0, 100) / 100; next = std::floor(dsp::clampd(ms, 5, 500) * .001 * sr);
        if (amtTo > 0 && !runs && !L.empty()) { runs = true; std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); amt = born = top = peak = loL = loR = 0; g = 1; }
        if (fresh || late <= 0) { late = next; fade = 1; goal = next; }
    }
    double goal = 0;
    int most() const { return (int)std::max(64., std::min({late, goal, next, double(kPiece)})); }   // so many frames can be worked out before the loop needs them
    // adds what comes round to the n frames that go in
    void in(float* l, float* r, int n) {
        for (int i = 0; i < n; i++) {
            const double e = std::max(std::fabs(l[i]), std::fabs(r[i])); topAt[i] = top = std::max(e, top * fallTop);
            if (fade >= 1 && goal != next) { goal = next; fade = 0; }
            const long long t = now + i; double a = L[(size_t)(t - (long long)late) & mask], b = R[(size_t)(t - (long long)late) & mask];
            if (fade < 1) {
                const size_t k = (size_t)(t - (long long)goal) & mask; a += (L[k] - a) * fade; b += (R[k] - b) * fade;
                if ((fade += step) >= 1) { late = goal; fade = 1; }
            }
            amt += (amtTo - amt) * cAmt; l[i] += (float)(a * amt); r[i] += (float)(b * amt);
        }
    }
    // keeps what came out of the chains, without what lies under 25 Hz and held at the level that was played
    void out(const float* l, const float* r, int n) {
        for (int i = 0; i < n; i++) {
            loL += (l[i] - loL) * cLow; loR += (r[i] - loR) * cLow; const double a = l[i] - loL, b = r[i] - loR;
            peak = std::max({std::fabs(a), std::fabs(b), peak * fallPeak}); const double to = peak > topAt[i] ? topAt[i] / peak : 1; if (born < 1) born = std::min(1., born + step); g += (to - g) * cG;
            const double x = held(a * g, topAt[i]) * born, y = held(b * g, topAt[i]) * born; const size_t k = (size_t)(now + i) & mask; L[k] = (float)x; R[k] = (float)y;
        }
        now += n;
        if (std::fabs(loL) < 1e-20) loL = 0;
        if (std::fabs(loR) < 1e-20) loR = 0;
        if (peak < 1e-20) peak = 0;
        if (top < 1e-12) top = 0;
        if (amtTo == 0 && amt < 1e-5) runs = false;
    }
    static double held(double v, double top) { const double a = std::fabs(v); return a <= top ? v : std::copysign(top + .25 * top * std::tanh(top > 0 ? (a - top) / (.25 * top) : 0), v); }
};

struct Rack : Processor {
    explicit Rack(RenderContext& c) : ctx(c) {}
    RenderContext& ctx;
    struct Branch {
        std::unique_ptr<Chain> chain;
        std::vector<JValue> had;       // each device's settings as it was last given them
        float gain = 1, pan = 0; bool on = true;
        float was = -1;                // the level the last block ended at (-1: none yet): a moved level or M / S glides over one block
        std::vector<float> L, R;
        int part = -1;                 // what it hears of a split sound (-1: all of it)
        float hears[3] = {1, 1, 1};    // how much of each part it was fed at the end of the last block: another part fades over one block
        DelayRing pad; int want = 0;   // a chain with less look-ahead than the longest one waits for it (the page's ftF33Lat)
    };
    std::vector<Branch> br;
    // What a macro turns: worked out when the rack or its settings change, so that a macro on a lane or a modulator only writes
    // numbers on the audio thread
    struct Turn { size_t chain, dev, map; JValue one; };
    std::vector<Turn> turns;
    static int latOf(const Branch& b, size_t upTo = (size_t)-1) { int l = 0; for (size_t k = 0; b.chain && k < b.chain->size() && k < upTo; k++) l += b.chain->slot(k).dev->proc().lookAhead(); return l; }
    Split split;
    struct Rest { float was[3] = {0, 0, 0}, goal[3] = {0, 0, 0}; DelayRing pad; std::vector<float> L, R; } rest;   // the parts no chain hears
    int longest() const { int l = 0; for (auto& b : br) l = std::max(l, latOf(b)); return l; }   // of the chains
    int lookAhead() const override { return br.empty() ? 0 : longest() + split.late; }
    Inner inner(size_t i) override {
        for (auto& b : br) { if (i < b.chain->size()) return {&b.chain->slot(i), latOf(b, i) + split.late}; i -= b.chain->size(); }
        return {};
    }
    bool harmonyIn = false;
    bool followsHarmony() const override { return harmonyIn; }
    void pads() {
        const int l = longest();
        harmonyIn = false;
        for (auto& b : br) {
            b.want = l - latOf(b);
            for (size_t k = 0; !harmonyIn && k < b.chain->size(); ++k) {
                auto& slot = b.chain->slot(k);
                const JValue& next = b.had[k];
                // A shell may still be fading out before taking these settings.
                harmonyIn = slot.dev->proc().followsHarmony() ||
                    magnet::effectFollowsHarmony(slot.type, next["psrc"].str(), next["ksrc"].str(),
                                                Params::toNumber(next["chordEcho"]) == 1);
            }
        }
    }
    float outG = 1, outWas = 1;
    BackIn loop;
    std::string sig;
    bool worklet() const override { return false; }
    void ready() override { build(); side = p; sideHad.clear(); for (auto& b : br) sideHad.push_back(b.had); }
    void flushTiny() override {}
    size_t chains() const { return br.size(); }
    size_t devicesIn(size_t i) const { return i < br.size() && br[i].chain ? br[i].chain->size() : 0; }
    // the devices of a chain that play: f(its place among them, its entry)
    template <class F> static void playing(const JValue& chain, F&& f) {
        if (chain.t != JValue::Object || chain["fx"].t != JValue::Array) return;
        size_t k = 0;
        for (auto& d : chain["fx"].a) if (d.t == JValue::Object && !(d["on"].t == JValue::Bool && !d["on"].b) && deviceOk(d["type"].str())) f(k++, d);
    }

    void build() {
        registerCoreDevices();
        br.clear(); sig = shape(p.v);
        const JValue& ch = p.v["ch"];
        if (ch.t == JValue::Array)
            for (auto& c : ch.a) {
                Branch b; b.chain.reset(new Chain(ctx));
                playing(c, [&](size_t, const JValue& d) { std::string err; b.had.push_back(effective(p.v, d)); b.chain->add(d["type"].str(), b.had.back(), err); });
                b.L.assign(kMaxBlock, 0.f); b.R.assign(kMaxBlock, 0.f);
                br.push_back(std::move(b));
            }
        const Split::Mode how = br.empty() ? Split::Whole : Split::of(p.v["split"].str());
        split.want(p.orNum("x1", 200), p.orNum("x2", 2500), p.nnNum("sens", 50), p.orNum("len", 80));
        split.make(how, ctx.sampleRate, kMaxBlock);
        loop.make(ctx.sampleRate); levels(); outWas = outG; pads(); findTurns();
        for (auto& b : br) for (int k = 0; k < 3; k++) b.hears[k] = b.part < 0 || b.part == k ? 1.f : 0.f;
        for (int k = 0; k < 3; k++) rest.was[k] = rest.goal[k];
        rest.L.assign(how ? kMaxBlock : 0, 0.f); rest.R.assign(how ? kMaxBlock : 0, 0.f);
        if (br.size() > 1 || how) {   // room for the look-ahead knobs and linear-phase switches of the devices in it
            int room = longest() + (int)(ctx.sampleRate * .03);
            for (auto& b : br) for (size_t k = 0; k < b.chain->size(); k++) if (b.chain->slot(k).type == "eq") room += 2048;
            for (auto& b : br) { b.pad.make(room); b.pad.start(b.want); }
            if (how) { rest.pad.make(room); rest.pad.start(longest()); }
        }
    }
    void levels() {
        if (br.empty()) loop.want(0, 30); else loop.want(p.orNum("back", 0), p.nnNum("after", 30));
        outG = dbGain(Params::toNumber(p.v["out"]));
        const JValue& ch = p.v["ch"]; if (ch.t != JValue::Array) return;
        bool solo = false; for (auto& c : ch.a) solo |= c.t == JValue::Object && Params::truthy(c["s"]);
        split.want(p.orNum("x1", 200), p.orNum("x2", 2500), p.nnNum("sens", 50), p.orNum("len", 80));
        bool heard[3] = {false, false, false};
        for (size_t i = 0; i < br.size() && i < ch.a.size(); i++) {
            const JValue& c = ch.a[i];
            br[i].part = split.mode ? Split::partOf(c["to"].str(), i, split.n) : -1;
            for (int k = 0; k < 3; k++) heard[k] |= br[i].part < 0 || br[i].part == k;
            const double g = Params::toNumber(c["g"]);
            br[i].gain = dbGain(std::isfinite(g) ? g : 0);
            double pn = Params::toNumber(c["pan"]); if (!std::isfinite(pn)) pn = 0;
            br[i].pan = (float)(pn < -1 ? -1 : pn > 1 ? 1 : pn);
            br[i].on = c.t == JValue::Object && (solo ? Params::truthy(c["s"]) : !Params::truthy(c["m"]));
        }
        for (int k = 0; k < 3; k++) rest.goal[k] = split.mode && k < split.n && !heard[k] && !solo ? 1.f : 0.f;   // a muted chain still has its part
    }
    // ---- a changed device in the rack: worked out on the thread that sends it, so that the sound thread takes no memory
    struct Plan { bool same = true; std::vector<std::vector<JValue>> had, say; std::vector<Turn> turns; };   // had: each device's settings, say: the message with them
    Post<Plan> post; Params side; std::vector<std::vector<JValue>> sideHad;   // side: the settings as the sending thread knows them (a macro on a lane is only in p)
    void bring(const JValue& np) override {
        side.assign(np);
        bool lists = false; for (auto& kv : np.o) lists |= kv.second.t != JValue::Number;
        if (!lists) return;
        auto plan = std::make_unique<Plan>(); plan->same = shape(side.v) == sig;
        const JValue& ch = side.v["ch"];
        if (plan->same && ch.t == JValue::Array) {
            for (size_t i = 0; i < br.size() && i < ch.a.size(); i++) {
                std::vector<JValue> had, say;
                playing(ch.a[i], [&](size_t k, const JValue& d) {
                    had.push_back(effective(side.v, d)); say.push_back(had.back());
                    if (k < br[i].chain->size() && !(i < sideHad.size() && k < sideHad[i].size() && sameValue(sideHad[i][k], had.back()))) br[i].chain->slot(k).dev->proc().bring(say.back());
                });
                plan->had.push_back(std::move(had)); plan->say.push_back(std::move(say));
            }
            sideHad = plan->had; plan->turns = turnsOf(side.v, plan->had);
        }
        post.put(std::move(plan)); markBrought(np);
    }
    void follow(Plan& n) {
        turns.swap(n.turns);   // (the old ones go with the plan; a new shape has none)
        if (!n.same) return;   // the app reloads the track then
        for (size_t i = 0; i < br.size() && i < n.had.size(); i++)
            for (size_t k = 0; k < n.had[i].size() && k < br[i].had.size() && k < br[i].chain->size(); k++) {
                if (sameValue(n.had[i][k], br[i].had[k])) continue;
                br[i].had[k].o.swap(n.had[i][k].o); Params::Give give; br[i].chain->slot(k).dev->set(n.say[i][k]);
            }
        macros(); pads();
    }
    void set(const JValue& np) override {
        const bool brought = wasBrought(np);
        Processor::set(np);
        if (brought) { levels(); if (!post.take([&](Plan& n) { follow(n); })) macros(); return; }
        bool numbers = true; for (auto& kv : np.o) numbers &= kv.second.t == JValue::Number;
        levels();
        if (numbers) { macros(); return; }        // the macros and the output: what a lane or a modulator moves
        if (shape(p.v) != sig) { turns.clear(); return; }   // the app reloads the track for a new shape; the macro places are stale
        knobs(); findTurns();
    }
    // the devices whose settings changed get them (macros and the page's own values)
    void knobs() {
        const JValue& ch = p.v["ch"];
        if (ch.t != JValue::Array) return;
        for (size_t i = 0; i < br.size() && i < ch.a.size(); i++)
            playing(ch.a[i], [&](size_t k, const JValue& d) {
                if (k >= br[i].chain->size() || k >= br[i].had.size()) return;
                JValue now = effective(p.v, d); if (sameValue(now, br[i].had[k])) return;
                { Params::Give whole(false); br[i].chain->slot(k).dev->set(now); }   // (now is remembered below)
                br[i].had[k] = std::move(now);
            });
        pads();
    }
    void findTurns() { std::vector<std::vector<JValue>> had; for (auto& b : br) had.push_back(b.had); turns = turnsOf(p.v, had); }
    std::vector<Turn> turnsOf(const JValue& all, const std::vector<std::vector<JValue>>& had) const {
        std::vector<Turn> turns; const JValue &ch = all["ch"], &mm = all["mm"];
        if (ch.t != JValue::Array || mm.t != JValue::Array) return turns;
        for (size_t i = 0; i < br.size() && i < ch.a.size() && i < had.size(); i++)
            playing(ch.a[i], [&](size_t k, const JValue& d) {
                if (k >= br[i].chain->size() || k >= had[i].size() || d["id"].t != JValue::String) return;
                for (size_t q = 0; q < mm.a.size(); q++) {
                    if (mm.a[q].t != JValue::Object || mm.a[q]["d"].str() != d["id"].s || had[i][k][mm.a[q]["k"].str()].t != JValue::Number) continue;
                    Turn t{i, k, q, JValue()}; t.one.t = JValue::Object; t.one.o.emplace_back(mm.a[q]["k"].str(), had[i][k][mm.a[q]["k"].str()]);
                    turns.push_back(std::move(t));
                }
            });
        return turns;
    }
    void macros() {
        bool any = false;
        for (Turn& t : turns) {
            double v; if (!macroValue(p.v, p.v["mm"].a[t.map], v) || v == t.one.o[0].second.n) continue;
            t.one.o[0].second.n = v; any = true;
            for (auto& kv : br[t.chain].had[t.dev].o) if (kv.first == t.one.o[0].first) kv.second.n = v;
            br[t.chain].chain->slot(t.dev).dev->set(t.one);
        }
        if (any) pads();
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        monoOut = false;
        if (br.empty()) { for (int i = 0; i < n; i++) { oL[i] = L[i] * outG; oR[i] = R[i] * outG; } return; }
        if (!loop.runs) { chainsOf(L, R, oL, oR, n, outG, keyPos, monoIn); outWas = outG; return; }
        // the chains in pieces that are shorter than the way back; the rack's own level comes after them
        const float was = outWas, k = outG; const double f0 = ctx.currentFrame;
        if (!round) { for (auto& b : br) if (b.was > 0) b.was = was > 1e-6f ? b.was / was : -1; restWas = 1; }
        round = true;
        float iL[kMaxBlock], iR[kMaxBlock];
        for (int i = 0; i < n;) {
            const int m = std::min(n - i, loop.most());
            for (int j = 0; j < m; j++) { iL[j] = L[i + j]; iR[j] = R[i + j]; }
            loop.in(iL, iR, m); ctx.currentFrame = f0 + i;
            chainsOf(iL, iR, oL + i, oR + i, m, 1.f, keyPos + i, false);
            loop.out(oL + i, oR + i, m); i += m;
        }
        ctx.currentFrame = f0;
        for (int i = 0; i < n; i++) { const float g = was + (k - was) * (float)(i + 1) / (float)n; oL[i] *= g; oR[i] *= g; }
        outWas = k;
        if (!loop.runs) { round = false; for (auto& b : br) if (b.was > 0) b.was *= k; restWas = k; }
    }
    float restWas = -1;   // the level the untouched parts had at the end of the last block
    bool round = false;   // the last block went the way with the loop: a chain's level is kept without the rack's own
    void chainsOf(const float* L, const float* R, float* oL, float* oR, int n, float outG, int keyAt, bool monoIn) {
        for (int i = 0; i < n; i++) { oL[i] = 0; oR[i] = 0; }
        float pL[kMaxBlock], pR[kMaxBlock];
        if (split.mode) { split.run(L, R, n); measure(n); }
        for (auto& b : br) {
            const float to = b.on ? b.gain * outG : 0.f, from = b.was < 0 ? to : b.was;
            b.was = to;
            if (!b.on && from == 0.f) continue;
            float* bl = b.L.data(); float* bR = b.R.data();
            bool mono = monoIn;
            if (!split.mode) for (int i = 0; i < n; i++) { bl[i] = L[i]; bR[i] = R[i]; }
            else {
                float to3[3]; for (int k = 0; k < 3; k++) to3[k] = b.part < 0 || b.part == k ? 1.f : 0.f;
                partsInto(bl, bR, n, b.hears, to3); mono = monoIn && split.mode != Split::LR;
            }
            int behind = std::max(0, songBehind) + split.late;
            for (size_t k = 0; k < b.chain->size(); k++) {
                auto& slot = b.chain->slot(k);
                slot.dev->callOff = keyAt;   // their keys are the track's whole block
                if (harmonyIn && slot.on) {
                    Processor& pr = slot.dev->proc();
                    if (pr.followsHarmony()) pr.songBehind = behind;
                    behind += pr.lookAhead();
                }
            }
            b.chain->process(bl, bR, n, &mono);
            b.pad.run(bl, bR, n, b.want, std::max(64, (int)(ctx.sampleRate * .02)));
            panFixed(b.pan, bl, bR, mono, pL, pR, (size_t)n);
            if (from == to) for (int i = 0; i < n; i++) { oL[i] += pL[i] * to; oR[i] += pR[i] * to; }
            else for (int i = 0; i < n; i++) { const float g = from + (to - from) * (float)(i + 1) / (float)n; oL[i] += pL[i] * g; oR[i] += pR[i] * g; }
        }
        if (split.mode) {   // the parts nobody hears, as late as the chains and at the rack's level
            float* l = rest.L.data(); float* r = rest.R.data();
            partsInto(l, r, n, rest.was, rest.goal); rest.pad.run(l, r, n, longest(), std::max(64, (int)(ctx.sampleRate * .02)));
            const float a = restWas < 0 ? outG : restWas; restWas = outG;
            for (int i = 0; i < n; i++) { const float g = a + (outG - a) * (float)(i + 1) / (float)n; oL[i] += l[i] * g; oR[i] += r[i] * g; }
        }
    }
    // the parts, each as much as asked, gliding there over the block
    void partsInto(float* l, float* r, int n, float* was, const float* to) {
        for (int i = 0; i < n; i++) l[i] = r[i] = 0;
        for (int k = 0; k < split.n; k++) {
            const float a = was[k], b = to[k]; was[k] = b;
            if (a == 0.f && b == 0.f) continue;
            const float *x = split.L[k].data(), *y = split.R[k].data();
            if (a == b) for (int i = 0; i < n; i++) { l[i] += x[i] * b; r[i] += y[i] * b; }
            else for (int i = 0; i < n; i++) { const float g = a + (b - a) * (float)(i + 1) / (float)n; l[i] += x[i] * g; r[i] += y[i] * g; }
        }
    }
    // how loud each part is, for the picture: the peak of a window of 1024 frames
    float top[3] = {0, 0, 0}, told[3] = {0, 0, 0}; int topN = 0; uint32_t topSeq = 0;
    void measure(int n) {
        for (int k = 0; k < split.n; k++) for (int i = 0; i < n; i++) top[k] = std::max(top[k], std::max(std::fabs(split.L[k][(size_t)i]), std::fabs(split.R[k][(size_t)i])));
        if ((topN += n) < 1024) return;
        for (int k = 0; k < 3; k++) { told[k] = std::isfinite(top[k]) ? top[k] : 0.f; top[k] = 0; }
        topN = 0; topSeq++;
    }
    int drRead(float* o, uint32_t& seq) const override { if (!split.mode) return 0; seq = topSeq; for (int k = 0; k < 3; k++) o[k] = told[k]; return 3; }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"chains", (double)br.size()}}; }
};

}  // namespace rack
}  // namespace al
