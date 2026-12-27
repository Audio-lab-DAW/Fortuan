// More than one sound card at once (Settings > Audio > Several sound cards). The output that is open leads; every card in the list
// plays the same sound, kept in step with it (dsp/al_follow.h).
//
//   {"cmd":"cards","ms":0..500,"list":"[{\"uid\":...,\"ms\":0..500,\"db\":-60..0},...]"}: the cards beside the leader, each this much
//     later ("ms" outside: the leader). An empty list = the leader alone, and then its sound is not touched.
//   {"cmd":"cardstat"}: each card's state, how far its crystal is off, gaps
//   {"cmd":"cardline"[,"uid":input][,"ch":0..][,"db":-60..-6]}: a chirp from every card in turn; {"ev":"cardline","ok":b,"ms":[leader, cards...]}
//     says how much later each has to play so that all arrive together. "cardlinestop" ends it.
//
// So that a card with a long way of its own is not late, the leader itself plays as much later as the slowest needs (leadFrames()):
// recordings and the playhead count it as the output's latency.
#pragma once
#include "../../dsp/al_lineup.h"
#include "../../common/coreaudio.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace al {
namespace np {

struct Cards {
    static constexpr int MOST = 4;                                 // beside the leader
    struct Want { std::string uid; double ms = 0, db = 0; };
    struct Card {
        Cards* all = nullptr; int index = 0; Want want; uint32_t dev = 0; bool open = false; std::string error; double latency = 0, block = 0, rate = 0;
        OutputStream stream; follow::Follower follow;
        static void render(void* u, float** out, int, int n) {
            Card& c = *(Card*)u; const Cards& A = *c.all;
            c.follow.pull(A.feed, out[0], out[1], n, clock(), c.rate, [&](int64_t p) { return A.heard(p, c.index + 1); });
        }
    };
    static double clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static double latencyOf(const DeviceInfo& d) { return d.rate > 0 ? (d.latency + d.safetyOffset + d.streamLatency + d.buffer) / d.rate : 0; }

    // ---- the command thread
    // every card in its place again: a new list, or a device that came, went or changed (cards that run as they should go on)
    void set(const std::vector<Want>& v, double leaderMs, uint32_t leader) {
        std::lock_guard<std::mutex> g(m); ms = leaderMs;
        std::vector<std::unique_ptr<Card>> keep;
        for (const Want& w : v) {
            std::unique_ptr<Card> c;
            for (auto& o : cards) if (o && o->want.uid == w.uid) { c = std::move(o); break; }
            if (!c) c = std::make_unique<Card>();
            c->want = w; keep.push_back(std::move(c));
        }
        for (auto& o : cards) if (o) o->stream.stop();
        cards = std::move(keep); placeAll(leader);
    }
    void place(uint32_t leader) { std::lock_guard<std::mutex> g(m); if (!cards.empty()) placeAll(leader); }   // the leader opened, closed (0) or has another buffer
    void close() { std::lock_guard<std::mutex> g(m); for (auto& c : cards) c->stream.stop(); cards.clear(); on = false; delay = 0; extra = 0; }
    double leadFrames() const { return extra.load(std::memory_order_relaxed); }
    std::mutex m; std::vector<std::unique_ptr<Card>> cards; double ms = 0;   // m: the list
private:
    void placeAll(uint32_t leader) {
        if (!leader) { for (auto& c : cards) { c->stream.stop(); c->open = false; c->error = "no output is open"; } on = false; delay = 0; extra = 0; return; }
        const DeviceInfo L = deviceInfo(leader); const double lead = latencyOf(L); double wait = 0; bool any = false;
        for (size_t i = 0; i < cards.size(); i++) {
            Card& c = *cards[i]; c.all = this; const uint32_t dev = deviceByUid(c.want.uid); const DeviceInfo d = dev ? deviceInfo(dev) : DeviceInfo();
            const bool can = dev && dev != leader && d.outChannels > 0 && d.rate > 0;
            if (c.open && (!can || dev != c.dev || d.rate != c.rate || c.index != (int)i || !c.stream.running)) { c.stream.stop(); c.open = false; }
            c.index = (int)i; c.error = can ? "" : dev && dev == leader ? "it leads already" : dev ? "it has no outputs" : "not connected"; c.dev = dev;
            if (!can) { c.follow.state = follow::Follower::waiting; continue; }
            c.rate = d.rate; c.latency = latencyOf(d); c.block = d.buffer / d.rate; c.follow.gain = (float)std::pow(10.0, c.want.db / 20);
            wait = std::max(wait, c.block + .008 + c.latency - lead - c.want.ms / 1000); any = true;   // .008: a callback that comes early, the reader's reach
        }
        delay.store(any ? wait + ms / 1000 : 0); extra.store(any ? (wait + ms / 1000) * L.rate : 0);
        for (auto& p : cards) {
            Card& c = *p; if (!c.error.empty()) continue;
            c.follow.lag = wait + c.want.ms / 1000 + lead - c.latency;
        }
        on.store(any);
        for (auto& p : cards) if (Card& c = *p; c.error.empty() && !c.open) { c.follow.state = follow::Follower::waiting; c.open = c.stream.start(c.dev, Card::render, &c, c.error); if (!c.open && c.error.empty()) c.error = "it did not open"; }
    }
public:
    // ---- the leader's thread, at the very end of its render
    void run(float* L, float* R, int n, double rate) {
        const double D = delay.load(std::memory_order_relaxed); const bool now = on.load(std::memory_order_relaxed);
        if (!now && cur == 0 && mixed <= 0) { was = false; return; }
        if (!was) { was = true; from = to = 0; }
        if (line.load(std::memory_order_acquire)) {                // lining up: only the chirps
            const int64_t w = feed.end.load(std::memory_order_relaxed); if (base < 0) base = begun.load() ? w : -1;
            for (int i = 0; i < n; i++) { float v = 0; if (base >= 0) { const int64_t p = w + i - base, k = p / slot, q = p % slot; if (p >= 0 && k < slots && q < (int64_t)sound.size()) v = sound[(size_t)q]; } L[i] = R[i] = v; }
            baseOut.store(base, std::memory_order_release);
        }
        feed.push(L, R, n, clock(), rate);
        const double want = now ? D * rate : 0;
        if (std::fabs(want - to) > .5 && mixed <= 0) { from = to; to = std::round(want); mixed = 1; }
        cur = to; const int64_t w = feed.end.load(std::memory_order_relaxed) - n;
        for (int i = 0; i < n; i++) {
            const int64_t a = w + i - (int64_t)to, b = w + i - (int64_t)from; const bool h = heard(a, 0); float x = a >= 0 && h ? feed.left(a) : 0, y = a >= 0 && h ? feed.right(a) : 0;
            if (mixed > 0) { const float m = (float)mixed; x += ((b >= 0 ? feed.left(b) : 0) - x) * m; y += ((b >= 0 ? feed.right(b) : 0) - y) * m; mixed -= 1 / (.02 * rate); }
            L[i] = x; R[i] = y;
        }
    }
    bool fed() const { return on.load(std::memory_order_relaxed) || line.load(std::memory_order_relaxed) || listen.load(std::memory_order_relaxed); }   // it needs every block of the leader (rest.inc)
    bool heard(int64_t p, int who) const {                         // who: 0 = the leader
        if (!line.load(std::memory_order_relaxed)) return true;
        const int64_t b = baseOut.load(std::memory_order_acquire); if (b < 0 || p < b) return false;
        const int64_t k = (p - b) / slot; return k < slots && (int)(k % (slots - 1)) == who;
    }

    // ---- lining up. arm() on the command thread with the streams open; in() on the input's
    void arm(double outRate, double inRate, int inCh, double level) {
        disarm(); const int n = (int)cards.size() + 1; slots = n + 1; slot = (int64_t)(follow::kSlot * outRate); sound = follow::chirp(outRate, level);
        iRate = inRate; ch = std::max(0, inCh); heardIn.assign((size_t)((slots * follow::kSlot + .3) * inRate), 0.f); iPos = 0; base = -1; baseOut = -1; begun = false; finished = false;
        line.store(true, std::memory_order_release); listen.store(true);
    }
    void disarm() { listen = false; line = false; while (busy.load()) std::this_thread::yield(); std::this_thread::sleep_for(std::chrono::milliseconds(60)); }   // the leader's block that saw it has ended
    bool lining() const { return listen.load(std::memory_order_relaxed); }
    bool done() const { return finished.load(std::memory_order_acquire); }
    double seconds() const { return slots * follow::kSlot + .3; }
    void in(const float* const* x, int channels, int n) {
        if (!lining()) return;
        busy = true;
        if (listen.load()) {
            begun = true; const float* a = channels > 0 ? x[std::min(ch, channels - 1)] : nullptr;
            for (int i = 0; a && i < n && iPos < heardIn.size(); i++) heardIn[iPos++] = a[i];
            if (iPos >= heardIn.size()) finished.store(true, std::memory_order_release);
        }
        busy = false;
    }
    std::vector<double> measure(int* which) const { return follow::lineUp(heardIn, iRate, slots - 1, which); }   // after disarm()
    std::atomic<bool> cancel{false}, working{false};

private:
    friend struct Card;
    follow::Feed feed;
    std::atomic<bool> on{false}, line{false}, listen{false}, begun{false}, finished{false}, busy{false}; std::atomic<double> delay{0}, extra{0};
    std::atomic<int64_t> baseOut{-1};
    bool was = false; double from = 0, to = 0, cur = 0, mixed = 0; int64_t base = -1;   // the leader's thread
    std::vector<float> sound, heardIn; int64_t slot = 96000; int slots = 2, ch = 0; double iRate = 48000; size_t iPos = 0;
};

}  // namespace np
}  // namespace al
