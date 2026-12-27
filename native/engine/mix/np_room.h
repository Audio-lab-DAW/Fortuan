// Room correction at the very end of what the device plays: the sweep that measures a room, and the bells that put it right
// (dsp/al_roomfit.h works them out). Behind every meter, so no export, stem or recording of the song has it.
//
//   {"cmd":"roomsweep"[,"uid":input][,"ch":0..][,"db":-60..-6]}: one sweep through both speakers (6 s) while the input is
//     recorded; {"ev":"roomsweep"} says what this spot sounds like. The song stops for it and the correction is off meanwhile.
//     {"cmd":"roomstop"} ends it early, without an answer.
//   {"cmd":"roomeq","bells":"[[hz,dB,q],...]","trim":-24..0}: the correction from now on, faded in 20 ms; no bells = none, and
//     then not one sample is touched. Peaks are held under the safety ceiling again, because bells move them.
//
// Everything runs on the device's threads through atomics: no lock, no allocation.
#pragma once
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_roomfit.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace al {
namespace np {

struct RoomEq {
    static constexpr int MOST = 16;
    void set(const std::vector<room::Bell>& b, double trimDb) {   // the command thread
        gen.fetch_add(1);                                          // odd: being written
        count = (int)std::min<size_t>(MOST, b.size());
        for (int i = 0; i < count; i++) { hz[i] = (float)b[(size_t)i].hz; db[i] = (float)b[(size_t)i].db; q[i] = (float)b[(size_t)i].q; }
        trim = (float)trimDb;
        gen.fetch_add(1);
    }
    int bells() const { return count.load(); }
    bool on() const { return count.load() > 0 || trim.load() != 0; }

    // the device's thread. ceil: the safety ceiling as a linear level (above 1 = none: held at full scale)
    void process(float* L, float* R, int n, double rate, double ceil) {
        const uint32_t g = gen.load();
        if ((g != seen && !(g & 1) && fade <= 0) || rate != sr) take(g, rate);
        if (fade <= 0 && cur.plain()) return;
        bool quiet = true; for (int i = 0; i < n && quiet; i++) quiet = L[i] == 0 && R[i] == 0;
        still = quiet ? still + n : 0;
        if (still > rate) { if (still - n <= rate) { cur.reset(); old.reset(); fade = 0; } return; }   // a second of silence: at rest
        const double c = std::min(1.0, ceil), knee = .82 * c;
        const auto hold = [&](double x) { const double a = std::fabs(x); if (a <= knee) return x; const double y = knee + (c - knee) * std::tanh((a - knee) / (c - knee)); return x < 0 ? -y : y; };
        for (int i = 0; i < n; i++) {
            const double l = L[i], r = R[i]; double a = l, b = r; cur.run(a, b);
            if (fade > 0) { double x = l, y = r; old.run(x, y); a += (x - a) * fade; b += (y - b) * fade; fade -= step; }
            L[i] = (float)hold(a); R[i] = (float)hold(b);
        }
        cur.flush();
    }

private:
    struct Chain {
        int n = 0; double g = 1; dsp::Biquad l[MOST], r[MOST];
        bool plain() const { return n == 0 && g == 1; }
        void run(double& a, double& b) { a *= g; b *= g; for (int i = 0; i < n; i++) { a = l[i].run(a); b = r[i].run(b); } }
        void reset() { for (int i = 0; i < n; i++) { l[i].reset(); r[i].reset(); } }
        void flush() { for (int i = 0; i < n; i++) { l[i].flushState(); r[i].flushState(); } }
    };
    void take(uint32_t g, double rate) {
        Chain c; c.n = count.load(); c.g = std::pow(10.0, trim.load() / 20);
        for (int i = 0; i < c.n; i++) c.l[i] = c.r[i] = dsp::Biquad::bell(std::min((double)hz[i].load(), rate * .45), q[i].load(), db[i].load(), rate);
        if (gen.load() != g || (g & 1)) return;                    // it was written meanwhile: the next block takes it
        if (rate == sr) { old = cur; fade = 1; } else fade = 0;    // another rate: the old bells mean nothing any more
        cur = c; seen = g; sr = rate; step = 1 / (.02 * rate);
    }
    std::atomic<uint32_t> gen{0};
    std::atomic<int> count{0}; std::atomic<float> hz[MOST] = {}, db[MOST] = {}, q[MOST] = {}, trim{0.f};
    uint32_t seen = 0; double sr = 0, fade = 0, step = 0; int64_t still = 0; Chain cur, old;   // the device's thread only
};

struct RoomSweep {
    // the command thread; the streams are open. inCh: the input channel to listen to (-1 = the first)
    void arm(double outRate, double inRate, int inCh, double level) {
        disarm();
        top = std::min(room::topHz(outRate), room::topHz(inRate)); iRate = inRate; ch = std::max(0, inCh);
        sound = room::sweep(outRate, level, top); heard.assign((size_t)((room::kSweep + room::kTail) * inRate), 0.f);
        oPos = iPos = 0; finished = false; run.store(true);
    }
    void disarm() { run.store(false); while (busyOut.load() || busyIn.load()) std::this_thread::yield(); }
    bool on() const { return run.load(std::memory_order_relaxed); }
    bool done() const { return finished.load(std::memory_order_acquire); }
    room::Spot measure() const { return iPos ? room::measure(heard, iRate, top) : room::Spot{}; }   // after disarm()
    float peak() const { float m = 0; for (float v : heard) m = std::max(m, std::fabs(v)); return m; }

    void out(float* L, float* R, int n) {   // the output's thread: only the sweep sounds, once the input runs
        if (!on()) return;
        busyOut.store(true);
        if (run.load()) for (int i = 0; i < n; i++) L[i] = R[i] = live.load(std::memory_order_relaxed) && oPos < sound.size() ? sound[oPos++] : 0.f;
        busyOut.store(false);
    }
    void in(const float* const* x, int channels, int n) {   // the input's thread
        if (!on()) return;
        busyIn.store(true);
        if (run.load()) {
            live.store(true);
            const float* a = channels > 0 ? x[std::min(ch, channels - 1)] : nullptr;
            for (int i = 0; a && i < n && iPos < heard.size(); i++) heard[iPos++] = a[i];
            if (iPos >= heard.size()) { live.store(false); finished.store(true, std::memory_order_release); }
        }
        busyIn.store(false);
    }

private:
    std::atomic<bool> run{false}, busyOut{false}, busyIn{false}, live{false}, finished{false};
    double iRate = 48000, top = 20000; int ch = 0; size_t oPos = 0, iPos = 0;
    std::vector<float> sound, heard;
public:
    std::atomic<bool> cancel{false}, working{false};
};

}  // namespace np
}  // namespace al
