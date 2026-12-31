// SPDX-License-Identifier: GPL-3.0-or-later
// Detail (31 Dec 2026): the detail sliders of Upsample File (dsp/al_detail.h) inside the song. They need the whole sound and some
// seconds around every place, so the device cannot work on what passes. It plays what was rendered:
//   Rec     the sound that reaches the device, from the song's first frame to its end, and what al_detail.h must know about all of it
//   Take    what the sliders add to that sound and take away from it, a second at a time (Chunk)
//   Store   what the device plays now, by the device's id, so it outlives an edit
// The device adds the Take at the song's place to what passes. With no Take, or none for that second yet, the sound passes untouched,
// bit for bit: a render that no longer fits the song is taken away at once and never heard.
// Amount is a plain factor on the added part, so it follows the hand at once; every other dial renders again from the playhead on
// (parts/detail.inc has the thread for it, and makes the Rec while the song stands).
// Display report (drRead): input peak, 1 while a render is heard, then Bands::B levels of the input and as many of what is added (Amount
// is in them), dB: 58 numbers.
// The place is the graph's own (BusNode: the frame the node plays, minus what the sound waited on its way: songBehind). The Rec is
// made by the same count, so both always meet, whatever the delay compensation does.
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../../dsp/al_detail.h"
#include "device.h"

namespace al {
namespace detail {

struct Rec {
    std::string sig; double rate = 0; std::vector<float> L, R; dsp::DetailPlan plan;
    long frames() const { return (long)L.size(); }
    size_t bytes() const { return 2 * L.size() * sizeof(float); }
};
// how loud the sound is and how loud what is added to it, in B bands from 20 Hz to 24 kHz, T times a second: worked out with the render,
// so the picture costs nothing while it plays
struct Bands {
    static constexpr int B = 28, T = 8, N = 4096; float in[T][B], add[T][B];   // dB
    static double hz(double i) { return 20 * std::pow(1200.0, i / B); }
    static void of(const float* L, const float* R, long have, long from, double rate, float* out) {   // the N frames about `from`; have: how many L and R hold
        static thread_local dsp::ComplexFft<float> fft((size_t)N); static thread_local std::vector<float> re((size_t)N), im((size_t)N);
        for (long i = 0; i < N; i++) { const long f = from - N / 2 + i; const bool ok = f >= 0 && f < have; const float w = .5f - .5f * std::cos(6.2831853f * (float)i / N); re[(size_t)i] = ok ? L[f] * w : 0; im[(size_t)i] = ok ? R[f] * w : 0; }
        fft.run(re.data(), im.data(), false);
        for (int b = 0; b < B; b++) {
            const double lo = hz(b) * N / rate, hi = hz(b + 1) * N / rate; double p = 0;
            if (lo < N / 2) for (int k = std::max(1, (int)std::floor(lo)), e = std::max(k + 1, std::min((int)N / 2, (int)std::floor(hi))); k < e; k++) p += (double)re[(size_t)k] * re[(size_t)k] + (double)im[(size_t)k] * im[(size_t)k] + (double)re[(size_t)(N - k)] * re[(size_t)(N - k)] + (double)im[(size_t)(N - k)] * im[(size_t)(N - k)];
            out[b] = (float)std::max(-120.0, 10 * std::log10(p * 5.3333 / ((double)N * N) + 1e-13));   // both channels; a full-scale sine on both: about 0 dB
        }
    }
};
struct Chunk { uint32_t gen = 0; std::vector<float> L, R; Bands bands; };

struct Dials {   // as the device holds them, in percent
    static constexpr int N = 6;
    float v[N] = {};   // clarity, sharpen, new highs, inner detail, warmth, crunch
    static const char* key(int i) { static const char* const k[N] = {"cla", "sha", "air", "tex", "war", "cru"}; return k[i]; }
    bool operator==(const Dials& o) const { return std::memcmp(v, o.v, sizeof v) == 0; }
    bool none() const { for (float x : v) if (x > 0) return false; return true; }
    dsp::DetailSettings set() const {
        dsp::DetailSettings s; s.clarity = v[0] / 100; s.sharpen = v[1] / 100; s.air = v[2] / 100; s.texture = v[3] / 100; s.warmth = v[4] / 100; s.crunch = v[5] / 100;
        s.matchLoudness = false;   // one gain for the whole song would need the whole render first; every device has Match
        return s;
    }
};

// The reader (an audio thread) announces itself, then reads the pointer; the writer takes the pointer away, then waits until nobody
// is announced. Both sequentially consistent: either the reader sees the new pointer or the writer sees the reader
struct Readers {
    std::atomic<int> n{0};
    struct In { std::atomic<int>& n; explicit In(Readers& r) : n(r.n) { n.fetch_add(1); } ~In() { n.fetch_sub(1); } In(const In&) = delete; In& operator=(const In&) = delete; };
    void gone() const { while (n.load() != 0) std::this_thread::yield(); }
};

struct Take {
    std::shared_ptr<const Rec> rec; long len = 0; size_t count = 0;
    std::unique_ptr<std::atomic<Chunk*>[]> c; Readers in;
    explicit Take(std::shared_ptr<const Rec> r) : rec(std::move(r)), len(std::max(1L, (long)rec->rate)), count((size_t)((rec->frames() + len - 1) / len)), c(new std::atomic<Chunk*>[count ? count : 1]) {
        for (size_t i = 0; i < count; i++) c[i].store(nullptr);
    }
    ~Take() { for (size_t i = 0; i < count; i++) delete c[i].load(); }
    Take(const Take&) = delete; Take& operator=(const Take&) = delete;
    uint32_t genOf(size_t i) const { const Chunk* x = c[i].load(); return x ? x->gen : 0; }   // the writer's thread only
    // seconds [a, b) with these dials; false: stopped. gen is 1 or more
    bool render(size_t a, size_t b, const Dials& d, uint32_t gen, const std::function<bool()>& go = {}) {
        b = std::min(b, count); if (a >= b) return true;
        const long from = (long)a * len, n = std::min(rec->frames(), (long)b * len) - from;
        std::vector<float> oL((size_t)n), oR((size_t)n);
        if (!d.none()) {
            const float* in_[2] = {rec->L.data(), rec->R.data()}; float* out[2] = {oL.data(), oR.data()};
            if (!dsp::processDetailWindow(in_, out, (size_t)from, (size_t)n, rec->plan, d.set(), 0.0, nullptr, [&](float) { return !go || go(); })) return false;
            for (long i = 0; i < n; i++) {
                oL[(size_t)i] -= rec->L[(size_t)(from + i)]; oR[(size_t)i] -= rec->R[(size_t)(from + i)];
                if (!std::isfinite(oL[(size_t)i])) oL[(size_t)i] = 0;
                if (!std::isfinite(oR[(size_t)i])) oR[(size_t)i] = 0;
            }
        }
        for (size_t k = a; k < b; k++) {
            const long p = (long)(k - a) * len, m = std::min(len, n - p);
            std::unique_ptr<Chunk> x(new Chunk()); x->gen = gen; x->L.assign(oL.begin() + p, oL.begin() + p + m); x->R.assign(oR.begin() + p, oR.begin() + p + m);
            for (int q = 0; q < Bands::T; q++) {
                const long f = (2 * q + 1) * len / (2 * Bands::T);
                Bands::of(rec->L.data(), rec->R.data(), rec->frames(), from + p + f, rec->rate, x->bands.in[q]); Bands::of(oL.data(), oR.data(), n, p + f, rec->rate, x->bands.add[q]);
            }
            Chunk* old = c[k].exchange(x.release()); if (old) { in.gone(); delete old; }
        }
        return true;
    }
    size_t bytes() const { return rec->bytes() * 2; }
};

struct Store {
    std::string id;
    // from the device: its dials (Dials, a new gen each time they move) and the place it plays
    std::atomic<float> want[Dials::N]; std::atomic<uint32_t> wantGen{1}; std::atomic<int64_t> place{0};
    // to the device
    std::atomic<Take*> now{nullptr}; Readers in;
    // the writers' side, under m: the take that plays, and the last one that was taken away (Undo brings it back)
    std::mutex m; std::shared_ptr<Take> take, was;
    explicit Store(std::string i) : id(std::move(i)) { for (auto& w : want) w.store(0); }
    Dials dials(uint32_t& gen) const {   // the dials and their gen; a hand that moves them meanwhile makes another gen, and this runs again
        Dials d; gen = wantGen.load(std::memory_order_acquire); for (int i = 0; i < Dials::N; i++) d.v[i] = want[i].load(std::memory_order_relaxed); return d;
    }
    void dialsAre(const Dials& d) {   // the thread that owns the device
        bool same = true; for (int i = 0; i < Dials::N; i++) if (want[i].load(std::memory_order_relaxed) != d.v[i]) { same = false; want[i].store(d.v[i], std::memory_order_relaxed); }
        if (!same) wantGen.fetch_add(1, std::memory_order_acq_rel);
    }
    void put(std::shared_ptr<Take> t) {   // null: the sound passes. Not on an audio thread
        std::lock_guard<std::mutex> l(m); if (t == take) return;
        now.store(t.get()); in.gone(); if (take) was = take; take = std::move(t); if (was == take) was.reset();
    }
    std::shared_ptr<Take> playing() { std::lock_guard<std::mutex> l(m); return take; }
    // the next seconds to render for the dials as they stand: from the playhead on, then from the start; false: all done
    static bool next(const Take& t, uint32_t gen, int64_t place, size_t most, size_t& a, size_t& b) {
        if (!t.count) return false;
        const size_t at = (size_t)std::max<int64_t>(0, std::min<int64_t>((int64_t)t.count - 1, (place + t.len / 20) / t.len));   // 50 ms on: the second that is over by the time it is made is not worth it
        for (size_t k = 0; k < t.count; k++) {
            const size_t i = (at + k) % t.count; if (t.genOf(i) == gen) continue;
            a = i; b = i + 1; const size_t run = k < 2 ? 1 : most;   // the next two alone, so that they come at once; the others together: cheaper
            while (b < t.count && b - a < run && t.genOf(b) != gen) b++;
            return true;
        }
        return false;
    }
};
struct Registry {
    std::mutex m; std::map<std::string, std::weak_ptr<Store>> by;
    bool none() { std::lock_guard<std::mutex> l(m); for (auto& kv : by) if (!kv.second.expired()) return false; return true; }
};
inline Registry& registry() { static Registry r; return r; }
inline std::shared_ptr<Store> storeOf(const std::string& id) {
    Registry& g = registry(); std::lock_guard<std::mutex> l(g.m);
    for (auto it = g.by.begin(); it != g.by.end();) it = it->second.expired() ? g.by.erase(it) : std::next(it);
    auto s = g.by[id].lock(); if (!s) g.by[id] = s = std::make_shared<Store>(id); return s;
}

struct Detail : Processor {
    RenderContext& c; std::shared_ptr<Store> st; Rec* into = nullptr;   // into: a render that only records what comes in here
    explicit Detail(RenderContext& cx) : c(cx) {}
    // the playing song's device shares its Store by its id; one in an export has its own, filled before the export starts
    void ready() override { const JValue& id = p.at("_nbid"); st = c.taps && id.t == JValue::String && !id.s.empty() ? storeOf(id.s) : std::make_shared<Store>(""); read(); amt = amtTo; }
    void set(const JValue& np) override { Processor::set(np); read(); }
    bool wantsPlace() const override { return true; }
    // with a render it runs through silence: the place goes on, and what was added just before an attack is in the silence
    bool runsOnSilence() const override { return into || (st && st->now.load(std::memory_order_relaxed)); }
    void woke(double frames) override { t += (int64_t)frames; }
    void flushTiny() override {}
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; std::memcpy(o, rep, sizeof rep); return (int)(sizeof rep / sizeof(float)); }

    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const int64_t here = (int64_t)winStart + winOff;
        const bool rolls = RenderContext::rolling() && songBehind >= 0;
        if (!rolls) segN = 0;
        else if (!segN || here - segAt[top()] != t - segT[top()]) { segT[segN % SEG] = t; segAt[segN % SEG] = here; if (++segN >= 4 * SEG) segN -= 2 * SEG; }
        int64_t t0 = t - std::max(0, songBehind); t += n;
        if (oL != L) std::memcpy(oL, L, sizeof(float) * (size_t)n);
        if (oR != R) std::memcpy(oR, R, sizeof(float) * (size_t)n);
        if (into) {
            if (rolls) for (int i = 0; i < n; i++) { const int64_t f = placeAt(t0 + i); if (f >= 0 && f < into->frames()) { into->L[(size_t)f] = L[i]; into->R[(size_t)f] = R[i]; } }
            return;
        }
        float pk = 0; for (int i = 0; i < n; i++) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        rep[0] = pk; rep[1] = 0; ++seq_;
        Store& s = *st; Readers::In a(s.in); Take* k = s.now.load();
        if (k && k->rec->rate != c.sampleRate) k = nullptr;
        if ((!rolls || !k) && fade <= 0) { last[0] = last[1] = 0; key = 0; return; }
        const float step = 1.f / (.02f * (float)c.sampleRate);
        if (k) {
            Readers::In b(k->in); int64_t held = -1; const Chunk* x = nullptr;
            for (int i = 0; i < n; i++) {
                const int64_t f = rolls ? placeAt(t0 + i) : -1; float l = 0, r = 0; uint64_t of = 0;
                if (f >= 0 && f < k->rec->frames()) {
                    const int64_t q = f / k->len; if (q != held) { held = q; x = k->c[(size_t)q].load(); }
                    if (x) { const size_t j = (size_t)(f - q * k->len); if (j < x->L.size()) { l = x->L[j]; r = x->R[j]; of = (uint64_t)(uintptr_t)k * 31 + x->gen; } }
                }
                if (rolls && f == lastAt + 1 && key && (f < 0 || f >= k->rec->frames())) of = key;   // the song simply ends: nothing to hide
                if (f == 0 && !key && of && last[0] == 0 && last[1] == 0) { key = of; lastAt = -1; }   // and it simply begins: its first attack is whole
                // another render than the one heard last (new dials, a jump, the first second that is ready): no step, 20 ms
                if (of != key || (rolls && f != lastAt + 1)) { jump[0] = last[0] - l; jump[1] = last[1] - r; fade = 1; key = of; }
                lastAt = f; add(l, r, step, oL[i], oR[i]);
            }
            if (x && rolls && lastAt >= 0) {
                const int q = std::max(0, std::min(Bands::T - 1, (int)((lastAt - held * k->len) * Bands::T / k->len))); const float g = 20 * std::log10(std::max(1e-6f, amtTo)); rep[1] = 1;
                std::memcpy(rep + 2, x->bands.in[q], sizeof x->bands.in[q]); for (int b = 0; b < Bands::B; b++) rep[2 + Bands::B + b] = std::max(-120.f, x->bands.add[q][b] + g);
            }
            if (rolls) s.place.store(placeAt(t0 + n - 1) + 1, std::memory_order_relaxed);
        } else for (int i = 0; i < n; i++) {
            if (key) { jump[0] = last[0]; jump[1] = last[1]; fade = 1; key = 0; }
            add(0, 0, step, oL[i], oR[i]);
        }
    }

private:
    static constexpr int SEG = 32;
    int64_t t = 0, segT[SEG] = {}, segAt[SEG] = {}; int segN = 0;   // the frames that passed, and where in the song they were: a new line at every jump
    float rep[2 + 2 * Bands::B] = {}; uint32_t seq_ = 0;
    static_assert(2 + 2 * Bands::B <= DR_MAX, "the display report is too long");
    int64_t lastAt = -2; uint64_t key = 0;   // which render was heard last, 0: none
     float last[2] = {}, jump[2] = {}, fade = 0, amt = 1, amtTo = 1;
    int top() const { return (segN - 1) % SEG; }
    // the song's place of what came in at frame x: what waited on its way still belongs to the place before the jump
    int64_t placeAt(int64_t x) const {
        const int least = std::max(0, segN - SEG);
        for (int i = segN - 1; i >= least; i--) if (segT[i % SEG] <= x) return segAt[i % SEG] + x - segT[i % SEG];
        return segAt[least % SEG] + x - segT[least % SEG];
    }
    void add(float l, float r, float step, float& oL, float& oR) {
        if (fade > 0) { l += jump[0] * fade; r += jump[1] * fade; fade -= step; }
        last[0] = l; last[1] = r; amt += (amtTo - amt) * .002f;
        oL += l * amt; oR += r * amt;
    }
    void read() {
        auto num = [&](const char* k, double d, double hi) { const JValue& v = p.at(k); const double x = v.t == JValue::Undefined || v.t == JValue::Null ? d : Params::toNumber(v); return (float)(std::isfinite(x) ? std::max(0.0, std::min(hi, x)) : d); };
        amtTo = num("amt", 100, 200) / 100; if (!st) return;
        Dials d; for (int i = 0; i < Dials::N; i++) d.v[i] = num(Dials::key(i), 0, 300);
        st->dialsAre(d);
    }
};

}  // namespace detail
}  // namespace al
