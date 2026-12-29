// SPDX-License-Identifier: GPL-3.0-or-later
// Lines of singing that a voice network has finished (28 Dec 2026, wave 2 of the vocals), on their way from the app to the Vocal that plays
// them (native/instruments/vox.h, Ready), for the lead and for every double and harmony. The app and the engine are one program: the app puts a set of lines on the shelf under a number,
// the scene names the number ("vn", 16 hex digits; all 0 = nothing is finished yet), the instrument takes the set and gives it back when it gets another one.
//
// take() and give() run on the audio thread: no lock, no memory. put(), keep() and sweep() run on the app's thread; only sweep() frees.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace al {
namespace shelf {

constexpr double kRate = 24000;

struct Line {
    double at = 0;             // the engine beat of its first sample
    double from = 0, to = 0;   // the beats it sings
    int part = 0;              // which singer of the choir (vox.h, Choir::parts)
    double bps = 0;            // beats a second it was sung at, 0 = the set's
    std::shared_ptr<const std::vector<float>> wav;       // 24 kHz, silent at both ends
    std::vector<std::pair<float, float>> gain;           // seconds of it, how loud: straight between two of them
    double end(double b) const { return at + (double)wav->size() / kRate * b; }
};
struct Set {
    uint64_t id = 0; double bps = 2;   // beats a second it was sung at
    std::vector<Line> lines;           // in song order
    mutable std::atomic<int> users{0};
};

class Shelf {
public:
    static Shelf& get() { static Shelf s; return s; }
    // ---- audio thread
    const Set* take(uint64_t id) {
        if (!id) return nullptr;
        looking_.fetch_add(1); const Set* r = nullptr;
        for (auto& p : at_) if (const Set* s = p.load(); s && s->id == id) { s->users.fetch_add(1); r = s; break; }
        looking_.fetch_sub(1); return r;
    }
    static void hold(const Set* s) { if (s) s->users.fetch_add(1); }   // once more, by one that holds it already
    static void give(const Set* s) { if (s) s->users.fetch_sub(1); }

    // ---- the app's thread
    bool has(uint64_t id) const { for (auto& p : at_) if (const Set* s = p.load(); s && s->id == id) return true; return false; }
    bool put(std::unique_ptr<Set> s) {   // false: no place is left
        if (has(s->id)) return true;
        for (auto& p : at_) if (!p.load()) { p.store(s.release()); return true; }
        return false;
    }
    // frees every set that is not in `keep` and that no instrument plays
    void sweep(const std::vector<uint64_t>& keep) {
        for (auto& p : at_) {
            const Set* s = p.load(); if (!s) continue;
            bool k = false; for (uint64_t id : keep) k |= id == s->id;
            if (k || s->users.load()) continue;
            p.store(nullptr); while (looking_.load()) std::this_thread::yield();   // someone may have found it just now
            if (s->users.load()) p.store(s); else delete s;
        }
    }
    int count() const { int n = 0; for (auto& p : at_) n += p.load() != nullptr; return n; }

private:
    std::atomic<const Set*> at_[256] = {};
    std::atomic<int> looking_{0};
};

inline std::string nameOf(uint64_t id) { std::string s(16, '0'); for (int i = 15; i >= 0; i--, id >>= 4) s[(size_t)i] = "0123456789abcdef"[id & 15]; return s; }
inline uint64_t idOf(const std::string& s) {
    uint64_t r = 0; if (s.size() != 16) return 0;
    for (char c : s) { const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) return 0; r = r << 4 | (uint64_t)d; }
    return r;
}

}  // namespace shelf
}  // namespace al
