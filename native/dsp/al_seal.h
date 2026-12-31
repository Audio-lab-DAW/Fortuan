// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Sound seal: a fingerprint of what every track and every device of a song plays, small enough to live in the song's file.
// Two seals of one song, made on two computers or by two versions, say whether the sound is the same to the last bit, and if
// it is not, which device is the first to differ, how loud the difference is and where in the song it lies.
//
// Per point of the mixer (into a track's devices, after each device, after the fader, the Master):
//   hash    128 bits of all its samples: equal = the same sound, bit for bit
//   sketch  every sample is added to one of kK sums, picked and signed by a fixed pseudo-random rule. The sums of two seals,
//           subtracted and squared, give the energy of the DIFFERENCE of the two sounds (Johnson and Lindenstrauss; Alon,
//           Matias and Szegedy): the depth of a null test without either sound at hand. Off by about 1 dB (kK = 32: 25 %).
//   parts   the stretch in kParts equal parts, each with 32 bits of hash and its power: where the sounds part
// Header only: 421Thalamus fills it in a render (engine/mix/seal_ear.h), the app keeps and compares it.
#pragma once
#include "al_same.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace al::seal {

constexpr int kK = 32, kParts = 32;
constexpr double kSame = -90;    // dB: a difference this far under the sound itself is not worth a word. The convolution alone comes to -97 between Intel and ARM
constexpr double kFloor = -120;  // dBFS

struct Point {
    std::string track, id, type;            // the track; the device's id and type: "" + "in" = into the devices, "" + "out" = after fader and pan
    uint64_t h[2] = {};                     // the hash of it all
    float sk[kK] = {};
    uint32_t ph[kParts] = {};
    float pw[kParts] = {};                  // energy (the sum of the squares, both sides)
    double energy() const { double s = 0; for (float p : pw) s += p; return s; }
};
struct Seal {
    std::string app, system, name;          // the version, "mac arm64" and so on, the computer's own sign (never its name)
    std::string song;                       // what was rendered: a hash of the scene (empty: not known)
    double rate = 48000, from = 0, to = 0;  // beats
    uint64_t frames = 0; long long seed = 1;
    std::vector<Point> points;              // in the order of the signal; the Master's last
};

class Taker {                               // one point's sound, in blocks of any size, every sample once
public:
    Point p;
    void reset(uint64_t frames) { all_ = std::max<uint64_t>(1, frames); }
    void take(const float* L, const float* R, int n) {
        for (int i = 0; i < n; i++, at_++) {
            const int k = (int)std::min<uint64_t>(kParts - 1, at_ * kParts / all_);
            if (k != part_) close(k);
            const uint32_t a = bits(L[i]), b = bits(R[i]); const uint64_t w = (uint64_t)a << 32 | b;
            h0_ = (h0_ ^ w) * 0x9FB21C651E98DF25ull; h0_ ^= h0_ >> 32;
            h1_ = (h1_ + w) * 0xD6E8FEB86659FD93ull; h1_ ^= h1_ >> 29;
            float l, r; std::memcpy(&l, &a, 4); std::memcpy(&r, &b, 4);
            uint64_t x = at_ * 0x9E3779B97F4A7C15ull; x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 27;
            s_[x >> 59] += ((x >> 58 & 1) ? (double)l : -(double)l) + ((x >> 57 & 1) ? (double)r : -(double)r);
            e_ += (double)l * l + (double)r * r;
        }
    }
    Point& finish() {
        close(part_); p.h[0] = h0_; p.h[1] = h1_;
        for (int i = 0; i < kK; i++) p.sk[i] = (float)s_[i];
        return p;
    }
private:
    static uint32_t bits(float v) { uint32_t u; std::memcpy(&u, &v, 4); return (u << 1) == 0 || (u & 0x7f800000u) == 0x7f800000u ? 0 : u; }   // -0, NaN and infinity count as 0
    void close(int next) { p.ph[part_] = (uint32_t)(h0_ >> 32) ^ (uint32_t)h1_; p.pw[part_] = (float)e_; if (next != part_) { e_ = 0; part_ = next; h0_ += 1; } }
    uint64_t all_ = 1, at_ = 0, h0_ = 0x243F6A8885A308D3ull, h1_ = 0x13198A2E03707344ull; double s_[kK] = {}, e_ = 0; int part_ = 0;
};

inline double db(double power) { return power > 1e-30 ? 10 * al::smath::log10(power) : -300; }

struct Diff {                               // one point against its twin
    bool same = true;                       // bit for bit
    double rel = -300;                      // the difference against the sound itself, in the parts where they differ, dB
    double abs = -300;                      // the difference as a level, dBFS (mean over those parts)
    double level = 0;                       // how much louder the second one is, dB (both silent: 0)
    int first = -1, last = -1;              // the parts where they differ
    bool heard() const { return !same && rel > kSame && abs > kFloor; }
};
// the running hash means a part after the first difference always differs, so `last` looks at the power as well
inline Diff compare(const Point& a, const Point& b, uint64_t frames) {
    Diff d; if (a.h[0] == b.h[0] && a.h[1] == b.h[1]) return d;
    d.same = false; double e = 0, ea = 0, eb = 0;
    for (int i = 0; i < kParts; i++) if (a.ph[i] != b.ph[i]) { if (d.first < 0) d.first = i; }
    if (d.first < 0) d.first = 0;
    d.last = kParts - 1;
    for (int i = 0; i < kK; i++) { const double x = (double)a.sk[i] - b.sk[i]; e += x * x; }
    for (int i = d.first; i <= d.last; i++) { ea += a.pw[i]; eb += b.pw[i]; }
    const double n = std::max(1.0, (double)frames * (d.last - d.first + 1) / kParts * 2);
    d.rel = e <= 0 ? -300 : db(e / std::max(1e-30, std::max(ea, eb))); d.abs = db(e / n);
    d.level = ea > 1e-20 && eb > 1e-20 ? db(eb / ea) : ea > 1e-20 ? -300 : eb > 1e-20 ? 300 : 0;
    return d;
}

// ---- as bytes (little endian), for the song's file
inline std::string pack(const Seal& s) {
    std::string o = "FSEAL1\n";
    auto raw = [&](const void* p, size_t n) { o.append((const char*)p, n); };
    auto str = [&](const std::string& t) { const uint16_t n = (uint16_t)std::min<size_t>(t.size(), 65535); raw(&n, 2); raw(t.data(), n); };
    str(s.app); str(s.system); str(s.name); str(s.song);
    raw(&s.rate, 8); raw(&s.from, 8); raw(&s.to, 8); raw(&s.frames, 8); raw(&s.seed, 8);
    const uint32_t n = (uint32_t)s.points.size(); raw(&n, 4);
    for (auto& p : s.points) { str(p.track); str(p.id); str(p.type); raw(p.h, 16); raw(p.sk, sizeof p.sk); raw(p.ph, sizeof p.ph); raw(p.pw, sizeof p.pw); }
    return o;
}
inline bool unpack(const std::string& t, Seal& s) {
    size_t at = 7; bool ok = t.compare(0, 7, "FSEAL1\n") == 0;
    auto raw = [&](void* p, size_t n) { if (!ok || t.size() - at < n) { ok = false; return; } std::memcpy(p, t.data() + at, n); at += n; };
    auto str = [&](std::string& v) { uint16_t n = 0; raw(&n, 2); if (!ok || t.size() - at < n) { ok = false; return; } v.assign(t, at, n); at += n; };
    if (!ok) return false;
    str(s.app); str(s.system); str(s.name); str(s.song);
    raw(&s.rate, 8); raw(&s.from, 8); raw(&s.to, 8); raw(&s.frames, 8); raw(&s.seed, 8);
    uint32_t n = 0; raw(&n, 4); s.points.clear();
    for (uint32_t i = 0; ok && i < n; i++) { Point p; str(p.track); str(p.id); str(p.type); raw(p.h, 16); raw(p.sk, sizeof p.sk); raw(p.ph, sizeof p.ph); raw(p.pw, sizeof p.pw); if (ok) s.points.push_back(std::move(p)); }
    return ok && at == t.size();
}

}  // namespace al::seal
