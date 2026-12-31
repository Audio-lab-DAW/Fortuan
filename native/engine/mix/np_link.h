// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Ableton Link in 421Thalamus: the song keeps the beat of the other programs and devices on the same network.
// Two halves. `Session` is what the network says (engine/thalamus/link.cpp, over Ableton's library; the check has one of its own):
// a beat that runs at one tempo, whether anybody plays, how many others there are. `Sync` holds the playing song to it, on the
// device's thread:
//   Alone    the session follows the song: its beat is put where the song is, nothing in the sound changes, bit for bit.
//   Others   Play waits until the session is at the same place of the bar as the song's start; a jump while playing lands as far into
//            the bar as the session is; while it plays, the song is held to the session's beat. The sound card's crystal and the
//            network's clock differ by a few thousandths of a percent: the song gives way one sample at a time (`slip`). Further off
//            than OFFMOST it jumps once.
//   Tempo    the song's tempo goes to the session when it changes here. A change that came from the session (`followed`) does not go
//            back. What the others change reaches the song through the app (app/rest/link_sync.cpp), as an edit like any other.
// Times are microseconds of the session's clock, and mean the moment a sample leaves the speakers.
// No allocation, no lock, no waiting in anything the device's thread calls.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace al {
namespace link {

struct Session {
    virtual ~Session() = default;
    // the device's thread: take() reads the session once per callback, the rest works on what it read, give() sends what was changed
    virtual int64_t now() = 0;
    virtual void take() = 0;
    virtual void give() = 0;
    virtual int peers() = 0;                                 // the others; 0 = alone
    virtual double tempo() = 0;
    virtual double beatAt(double us, double bar) = 0;
    virtual bool playing() = 0;
    virtual double playingSince() = 0;
    virtual void setTempo(double bpm, double us) = 0;
    virtual void setBeat(double beat, double us, double bar) = 0;   // only while alone
    virtual void setPlaying(bool on, double us) = 0;
    virtual bool sharesPlay() = 0;
    // sound for the others (np_link_audio.h): a stereo channel, its first sample heard at `beat`
    virtual bool sends() { return false; }
    virtual void send(int channel, const float* L, const float* R, int frames, double beat, double bar, double rate) { (void)channel; (void)L; (void)R; (void)frames; (void)beat; (void)bar; (void)rate; }
};

inline double wrap(double v, double bar) { const double m = std::fmod(v, bar); return m < 0 ? m + bar : m; }                 // 0 to bar
inline double nearest(double v, double bar) { const double m = wrap(v, bar); return m >= bar / 2 ? m - bar : m; }             // -bar/2 to bar/2
inline bool sameTempo(double a, double b) { return std::fabs(a - b) <= 2e-5 * std::max(a, b); }                             // the network counts whole microseconds a beat

// When does a callback's first sample leave: a straight line through the last callbacks' times (they come a little late, never evenly)
struct CallbackClock {
    static constexpr int N = 256;
    double at[N] = {}, t[N] = {}, base = 0, first = 0, rate = 0; int n = 0, k = 0;
    void reset() { n = k = 0; base = 0; }
    double next(double now, int frames, double sr) {
        if (sr != rate) { rate = sr; reset(); }
        if (n == 0) first = now;
        const double x = base, y = now - first, plain = x / rate * 1e6;
        double sx = x, sy = y - plain, sxx = 0, sxy = 0;       // the line is fitted to what the times differ from an exact clock's
        t[k] = sy; at[k] = x; k = (k + 1) % N; n = std::min(n + 1, N);
        base += frames;
        sx = sy = 0; for (int i = 0; i < n; i++) { sx += at[i]; sy += t[i]; }
        const double mx = sx / n, my = sy / n;
        for (int i = 0; i < n; i++) { sxx += (at[i] - mx) * (at[i] - mx); sxy += (at[i] - mx) * (t[i] - my); }
        const double fit = n < 48 || sxx <= 0 ? my : my + sxy / sxx * (x - mx);   // the first half second: the mean, a slope would be guessed
        if (std::fabs(y - plain - fit) > 25000) { reset(); return next(now, frames, sr); }   // the card paused or was changed
        return first + plain + fit;
    }
};

// m samples become n: the same sound over a slightly different time. Exact at both ends, so blocks join without a step.
inline void slip(const float* in, int m, float* out, int n) {
    const int k = m - n; if (!k) { std::copy(in, in + n, out); return; }
    const double a = 1, b = std::max(2.0, n - 3.0);
    for (int i = 0; i < n; i++) {
        const double u = std::max(0.0, std::min(1.0, (i - a) / (b - a))), pos = i + k * u * u * (3 - 2 * u);
        const int j = (int)std::floor(pos); const float f = (float)(pos - j);
        auto x = [&](int q) { return in[std::max(0, std::min(m - 1, q))]; };
        if (f < 1e-6f) { out[i] = x(j); continue; }
        const float p = x(j - 1), c = x(j), d = x(j + 1), e = x(j + 2);
        out[i] = c + 0.5f * f * (d - p + f * (2 * p - 5 * c + 4 * d - e + f * (3 * (c - d) + e - p)));
    }
}

struct Sync {
    static constexpr double OFFMOST = 0.040, FROM = 0.0005, TO = 0.00005, FASTEST = 0.006, HEAD = 0.025;   // seconds; FASTEST: of the speed (10 cents)
    // what the app sets (any thread)
    std::atomic<Session*> session{nullptr}; std::atomic<bool> on{false}, joinStart{false}, fresh{false};
    std::atomic<double> bar{4}, offsetMs{0}, behindMs{0} /* sound comes over the network: the song waits this long for it (np_link_audio.h) */, follow[32] = {}; std::atomic<uint32_t> followN{0};
    void followed(double bpm) { follow[followN.fetch_add(1) % 32].store(bpm); }
    // what the app reads
    std::atomic<double> waitBeats{0}, offMs{0}; std::atomic<uint64_t> slips{0}, jumps{0}, blocks{0}; std::atomic<bool> held{false}, plays{false};

    // ---- the device's thread. begin: once per callback, before the song is made; true = Link is on
    Session* s = nullptr; double t0 = 0, sr = 48000; int others = 0;
    bool begin(int frames, double rate, double outLatency) {
        s = on.load(std::memory_order_acquire) ? session.load(std::memory_order_acquire) : nullptr;
        if (!s) { if (was) { was = rolling = false; clock.reset(); tempoSeen = 0; waitBeats = 0; held = false; } return false; }
        const double bm = behindMs.load(std::memory_order_relaxed); if (std::fabs(bm - behind) > 3) leap = true;   // a wait for the network that begins, changes or ends: one jump, not seconds of sliding
        behind = bm; was = true; sr = rate; s->take(); others = s->peers(); if (std::abs(input) > 8) input = 0;
        t0 = clock.next((double)s->now(), frames, rate) + outLatency / rate * 1e6 + (offsetMs.load(std::memory_order_relaxed) - bm) * 1e3;
        blocks.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    double heardAt(double frame) const { return t0 + frame / sr * 1e6; }       // sample `frame` of this callback
    double beatAt(double frame) const { return s->beatAt(heardAt(frame), bar.load(std::memory_order_relaxed)); }
    // the song's tempo here and now
    void tempo(double bpm) {
        if (!(bpm > 0)) return;
        if (tempoSeen > 0 && !sameTempo(bpm, tempoSeen) && !sameTempo(bpm, s->tempo())) {
            bool theirs = fresh.load(std::memory_order_relaxed) && others > 0;   // another song was opened: the session keeps its tempo
            for (auto& f : follow) theirs = theirs || sameTempo(bpm, f.load(std::memory_order_relaxed));
            if (!theirs) { s->setTempo(bpm, heardAt(0)); dirty = true; }
        } else if (tempoSeen == 0 && others == 0 && !sameTempo(bpm, s->tempo())) { s->setTempo(bpm, heardAt(0)); dirty = true; }
        if (tempoSeen > 0 && !sameTempo(bpm, tempoSeen)) fresh.store(false, std::memory_order_relaxed);
        tempoSeen = bpm;
    }
    // Play or a jump: the song is to start at `beat` after `wait` samples. Both may change: the start waits for the session's bar, a jump
    // while it plays (rolling) and a start that comes late go on inside the bar. lead: samples from the graph to the output.
    struct Start { double wait = 0, shift = 0; };   // samples; beats
    Start start(double beat, double wait, double lead, bool mayShift) {
        Start r; r.wait = wait; const bool join = joinStart.exchange(false); const double q = bar.load(std::memory_order_relaxed);
        waiting = false;
        if (others == 0) return r;
        const double T = std::max(wait, HEAD * sr), bpm = s->tempo(), here = s->beatAt(heardAt(T + lead), q), ahead = wrap(here - beat, q);   // how far the session is past the song's place in the bar
        if (mayShift && rolling) { r.wait = T; r.shift = ahead; return r; }
        if (mayShift && join && s->playing()) {              // somebody else pressed Play: their first beat may have been a moment ago
            const double since = here - s->beatAt(s->playingSince(), q);
            if (ahead < since + 0.02 && ahead > 1e-4) { r.wait = T; r.shift = ahead; return r; }
        }
        if (!rolling && s->sharesPlay() && !s->playing()) { s->setPlaying(true, heardAt(T + lead)); dirty = true; }   // now, not on the bar: the others wait for the same one
        double left = q - ahead; if (left >= q - 1e-4) left = 0;
        r.wait = T + left * 60 / bpm * sr; waiting = r.wait > T + 1; startBeat = beat; startLead = lead;
        return r;
    }
    // while the start waits: the tempo or the bar may move. `left` = samples to go; the answer = samples to go from now
    double waitOn(double left) {
        if (!waiting || others == 0 || left < 0.08 * sr) { waitBeats = left > 0 && waiting ? left / sr * s->tempo() / 60 : 0; return left; }
        const double q = bar.load(std::memory_order_relaxed), off = nearest(startBeat - s->beatAt(heardAt(left + startLead), q), q) * 60 / s->tempo() * sr;
        if (left + off > 0.04 * sr) left += off;
        waitBeats = left / sr * s->tempo() / 60;
        return left;
    }
    // how many samples more (or fewer) than the callback asks for the song makes this time; again = the song jumps to where the session is
    int slipFor(int frames, bool maySlip, bool mayJump, bool& again) {
        again = false; if (!rolling) return 0;
        const double q = bar.load(std::memory_order_relaxed), bpm = s->tempo();
        double e = nearest(count - (s->beatAt(heardAt(lead), q) - ref), q) * 60 / bpm;      // seconds the song is ahead
        if (others == 0) {
            if (std::fabs(e) > FROM) { s->setBeat(beatNow, heardAt(lead), q); dirty = true; settle(); e = 0; }
            offMs = 0; held = false; steering = false; rest = 0; return 0;
        }
        offMs.store(e * 1e3, std::memory_order_relaxed);
        if (!sameTempo(tempoSeen, bpm)) { steady = 0; held = false; return 0; }              // the app is still handing the new tempo to the song
        steady += frames / sr; held.store(std::fabs(e) < 0.003, std::memory_order_relaxed);
        if (std::fabs(e) < 0.002) leap = false;
        if (std::fabs(e) > (leap && mayJump ? 0.002 : OFFMOST)) { if (steady > 0.1 && mayJump) { again = true; leap = false; steady = 0; jumps++; } return 0; }
        if (!maySlip) return 0;
        steering = std::fabs(e) > (steering ? TO : FROM); if (!steering) { rest = 0; return 0; }
        rest -= std::max(-FASTEST, std::min(FASTEST, 2 * e)) * frames;
        const int k = (int)rest; rest -= k; if (k) slips.fetch_add((uint64_t)std::abs(k), std::memory_order_relaxed);
        return k;
    }
    // after the song was made: `made` samples of it, starting with song beat `beat` at sample `at` of the callback (at < 0: it went on).
    // `beats`: how many of the song's beats those were
    void went(int at, double beat, double beats, double lead_) {
        const double q = bar.load(std::memory_order_relaxed); lead = lead_;
        if (at >= 0) {
            const double T = heardAt(at + lead);
            if (others == 0) { s->setBeat(beat, T, q); dirty = true; }
            if (!rolling && s->sharesPlay() && !s->playing()) { s->setPlaying(true, T); dirty = true; }
            count = 0; ref = s->beatAt(T, q) - nearest(s->beatAt(T, q) - beat, q); beatNow = beat; rolling = true; steady = 0; steering = false; waiting = false; waitBeats = 0;
        }
        count += beats; beatNow += beats;
    }
    void moved(double beats) { count += beats; beatNow += beats; }   // the song was changed and stands elsewhere since the last callback
    void end(bool on_) {
        if (!on_) {
            if (playsWas && s->sharesPlay() && s->playing()) { s->setPlaying(false, heardAt(0)); dirty = true; }
            rolling = waiting = false; waitBeats = 0; held = false; steering = false;
        }
        playsWas = on_; plays.store(on_, std::memory_order_relaxed);
        if (dirty) { s->give(); dirty = false; }
    }
    bool rolling = false; int input = 0;                     // input: samples the listening tracks have to make up for (monFetch)
private:
    void settle() { ref = s->beatAt(heardAt(lead), bar.load(std::memory_order_relaxed)) - count; }
    CallbackClock clock; bool was = false, dirty = false, waiting = false, steering = false, playsWas = false, leap = false; double behind = 0;
    double tempoSeen = 0, startBeat = 0, startLead = 0, count = 0, ref = 0, beatNow = 0, lead = 0, rest = 0, steady = 0;
};

}  // namespace link
}  // namespace al
