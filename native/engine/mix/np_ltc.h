// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Audio time code (LTC, SMPTE ST 12-1): the time as a sound on a cable, for lights, video, tape and other DAWs (Ilja, 31 Dec 2026).
//   Gen     the signal at any moment, as a function of the time alone: no state, so a jump or a late block leaves no broken frame.
//   Reader  from the samples of an input: the frames, and at which sample each one ended. Any level, either polarity.
//   Chase   what the frames say, smoothed: locked or not, the time now, and how long a lost signal is bridged (freewheel).
// 80 bits a frame, biphase mark: a change at every bit's start, a second one in the middle of a 1. No allocation, no lock.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace al {
namespace ltc {

// frame rates, by number: what the signal counts and how fast it runs
enum Rate { k23976 = 0, k24 = 1, k25 = 2, k2997 = 3, k2997df = 4, k30 = 5, kRates = 6 };
inline int clampRate(int r) { return r < 0 || r >= kRates ? k25 : r; }
inline double fpsOf(int r) { static const double f[] = {24000.0 / 1001, 24, 25, 30000.0 / 1001, 30000.0 / 1001, 30}; return f[clampRate(r)]; }
inline int countOf(int r) { static const int n[] = {24, 24, 25, 30, 30, 30}; return n[clampRate(r)]; }   // frame numbers a second
inline const char* nameOf(int r) { static const char* n[] = {"23.976", "24", "25", "29.97", "29.97 drop", "30"}; return n[clampRate(r)]; }

struct Tc { int hh = 0, mm = 0, ss = 0, ff = 0; };
inline long long framesADay(int r) { return r == k2997df ? 2589408LL : (long long)countOf(r) * 86400; }
// the hh:mm:ss:ff of frame number n since 00:00:00:00 (drop frame: numbers 0 and 1 are left out each minute but every tenth)
inline Tc tcOf(long long n, int r) {
    const long long day = framesADay(r); n %= day; if (n < 0) n += day;
    if (r == k2997df) { const long long D = n / 17982, M = n % 17982; n += 18 * D + (M > 1 ? 2 * ((M - 2) / 1798) : 0); }
    const int F = countOf(r);
    Tc t; t.ff = (int)(n % F); t.ss = (int)(n / F % 60); t.mm = (int)(n / ((long long)F * 60) % 60); t.hh = (int)(n / ((long long)F * 3600) % 24);
    return t;
}
inline long long numberOf(const Tc& t, int r) {
    const long long F = countOf(r), mins = (long long)t.hh * 60 + t.mm;
    long long n = (mins * 60 + t.ss) * F + t.ff;
    if (r == k2997df) n -= 2 * (mins - mins / 10);
    return n;
}
// seconds since 00:00:00:00 of a frame's start, as the signal runs (and back)
inline double secondsOf(const Tc& t, int r) { return (double)numberOf(t, r) / fpsOf(r); }

// the 80 bits of one frame, bit i in bit (i % 8) of byte (i / 8)
inline void bitsOf(const Tc& t, int r, uint8_t out[10]) {
    std::memset(out, 0, 10);
    auto put = [&](int at, int n, int v) { for (int i = 0; i < n; i++) if (v >> i & 1) out[(at + i) / 8] |= (uint8_t)(1 << ((at + i) % 8)); };
    put(0, 4, t.ff % 10); put(8, 2, t.ff / 10); put(10, 1, r == k2997df ? 1 : 0);
    put(16, 4, t.ss % 10); put(24, 3, t.ss / 10);
    put(32, 4, t.mm % 10); put(40, 3, t.mm / 10);
    put(48, 4, t.hh % 10); put(56, 2, t.hh / 10);
    out[8] = 0xFC; out[9] = 0xBF;   // the sync word, 0011 1111 1111 1101 in the order sent
    // the correction bit makes the zeros even, so every frame starts the same way round
    int ones = 0; for (int i = 0; i < 80; i++) ones += out[i / 8] >> (i % 8) & 1;
    if ((80 - ones) & 1) put(r == k25 ? 59 : 27, 1, 1);
}

// The signal. at(sec): -1..1 at sec seconds since 00:00:00:00; `rise` = how long a change takes, in seconds (40 us, the
// standard's 25 to 65: steeper edges ring on a long cable and in a resampler).
struct Gen {
    int rate = k25;
    long long have = -1; int haveRate = -1; uint8_t bits[10] = {}; int ones[81] = {};   // ones[b]: 1 bits before bit b
    void frame(long long n) {
        if (n == have && rate == haveRate) return;
        have = n; haveRate = rate; bitsOf(tcOf(n, rate), rate, bits);
        ones[0] = 0; for (int i = 0; i < 80; i++) ones[i + 1] = ones[i] + (bits[i / 8] >> (i % 8) & 1);
    }
    float at(double sec, double rise = 40e-6) {
        if (sec < 0) return 0.f;
        const double pos = sec * fpsOf(rate) * 80;   // in bits
        const long long n = (long long)(pos / 80);
        frame(n);
        const double inF = pos - (double)n * 80; const int b = std::min(79, (int)inF); const double x = inF - b;
        const bool one = bits[b / 8] >> (b % 8) & 1;
        // changes since the frame's start: one for each bit begun, one more for each 1 whose middle is past
        const int changes = b + 1 + ones[b] + (one && x >= 0.5 ? 1 : 0);
        float v = changes & 1 ? 1.f : -1.f;
        const double half = std::min(0.2, rise * fpsOf(rate) * 80 / 2);   // half the rise, in bits
        const bool afterMid = one && x >= 0.5;
        const double since = afterMid ? x - 0.5 : x;
        const double until = one && x < 0.5 ? 0.5 - x : 1 - x;
        if (since < half) v *= (float)(since / half);
        else if (until < half) v *= (float)(until / half);
        return v;
    }
};

// What an input hears. feed(sample) answers true when a frame has just ended: tc, rate (as measured), and since = how many
// samples ago it ended (below 1).
struct Reader {
    double sr = 48000;
    Tc tc; int rate = k25; double since = 0; double fps = 25;
    // edges
    float dc = 0, env = 0, last = 0; int state = 0; double t = 0, lastEdge = 0, bit = 0; bool half = false;
    uint64_t lo = 0; uint16_t hi = 0; int nbits = 0;   // the last 80 bits: lo the older 64, hi the newest 16
    double frameStart = -1, mean = 0; int meanN = 0; bool sawDf = false;
    void reset(double rateHz) { *this = Reader(); sr = rateHz > 0 ? rateHz : 48000; }
    bool feed(float x) {
        t += 1;
        dc += (x - dc) * (float)std::min(1.0, 60.0 / sr);   // a coupling capacitor's offset goes
        const float y = x - dc;
        env = std::max(std::fabs(y), env * (float)(1 - 20.0 / sr));
        const float th = std::max(0.003f, env * 0.3f);   // down to about -46 dBFS
        const int now = y > th ? 1 : y < -th ? -1 : state;
        const float before = last; last = y;
        if (now == state) return false;
        const bool first = state == 0; state = now;
        // where between the last two samples the threshold was crossed
        const float edgeAt = now > 0 ? th : -th; const float d = y - before;
        const double frac = std::fabs(d) > 1e-9f ? std::max(0.0, std::min(1.0, (double)((edgeAt - before) / d))) : 1.0;
        const double edge = t - 1 + frac;
        if (first) { lastEdge = edge; return false; }
        const double iv = edge - lastEdge; lastEdge = edge;
        const double shortest = sr / (30.0 * 80 * 2) * 0.6, longest = sr / (23.976 * 80) * 1.5;
        if (iv < shortest || iv > longest) { bit = 0; half = false; nbits = 0; return false; }
        if (bit <= 0) { bit = iv; half = false; return false; }   // the first guess: put right by the next long one
        if (iv > bit * 1.5) { bit = iv; half = false; nbits = 0; return false; }   // the guess was a half: this is a whole bit
        if (iv > bit * 0.75) {   // a whole bit: 0
            bit += (iv - bit) * 0.1;
            if (half) { half = false; nbits = 0; }
            return push(0, edge);
        }
        bit += (iv * 2 - bit) * 0.1;
        if (!half) { half = true; return false; }
        half = false;
        return push(1, edge);
    }
    bool push(int b, double edge) {
        lo = (lo >> 1) | ((uint64_t)(hi & 1) << 63);
        hi = (uint16_t)((hi >> 1) | (b << 15));
        if (nbits < 80) nbits++;
        if (nbits < 80 || hi != 0xBFFC) return false;
        auto get = [&](int at, int n) { return (int)((lo >> at) & ((1u << n) - 1)); };
        Tc r;
        const int fu = get(0, 4), su = get(16, 4), mu = get(32, 4), hu = get(48, 4);
        r.ff = fu + 10 * get(8, 2); r.ss = su + 10 * get(24, 3); r.mm = mu + 10 * get(40, 3); r.hh = hu + 10 * get(56, 2);
        nbits = 0;
        if (fu > 9 || su > 9 || mu > 9 || hu > 9 || r.ff > 29 || r.ss > 59 || r.mm > 59 || r.hh > 23) return false;
        // the rate: the length of whole frames, averaged; drop frame says so itself
        const double len = frameStart >= 0 ? edge - frameStart : 0; frameStart = edge;
        const double nominal = bit * 80;
        if (len > nominal * 0.9 && len < nominal * 1.1) { meanN = std::min(meanN + 1, 100); mean += (len - mean) / meanN; }
        else { meanN = 0; mean = 0; }
        fps = sr / (meanN ? mean : nominal);
        sawDf = get(10, 1) != 0;
        static const int order[] = {k23976, k24, k25, k2997, k30};
        int best = k25; double err = 1e9;
        for (int k : order) { const double e = std::fabs(fps - fpsOf(k)); if (e < err) { err = e; best = k; } }
        rate = sawDf ? k2997df : best;
        tc = r; since = t - edge;
        return true;
    }
};

// Frames become a clock. Times are in seconds on any steady clock.
struct Chase {
    double freewheel = 0.5;        // a lost signal is bridged this long
    bool locked = false; int rate = k25;
    double value = 0, at = 0;      // the time code (seconds) at the moment `at`
    long long lastN = -1; int run = 0; double heard = -1e9, good = -1e9;   // good: the last frame that counted on
    void reset() { const double f = freewheel; *this = Chase(); freewheel = f; }
    // a frame that ended at `when`
    void frame(const Tc& tc, int r, double when) {
        const long long n = numberOf(tc, r);
        run = (r == rate && lastN >= 0 && n == (lastN + 1) % framesADay(r) && when - heard < 2.5 / fpsOf(r)) ? run + 1 : 1;
        lastN = n; rate = r; heard = when;
        if (run < 3) return;   // three in a row: a single misread moves nothing
        const double v = (double)(n + 1) / fpsOf(r);   // it has ended: the next one begins
        const double want = value + (when - at);
        value = locked && std::fabs(v - want) < 0.5 / fpsOf(r) ? want + (v - want) * 0.1 : v;   // callbacks jitter: follow gently
        at = when; good = when; locked = true;
    }
    // is there a time now? (false once the signal has been gone for longer than the freewheel)
    bool running(double now) { if (locked && now - good > freewheel + 1.5 / fpsOf(rate)) { locked = false; run = 0; lastN = -1; } return locked; }
    double time(double now) const { return value + (now - at); }
};

}  // namespace ltc
}  // namespace al
