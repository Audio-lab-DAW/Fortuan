// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The notes Catch plays elsewhere, told to the app: for a MIDI output, and for Record and Capture on the track it plays.
// The audio thread never waits; the app takes them every millisecond while a Catch sends.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace al {
namespace catchn {

struct Told { char to[48]; char port[96]; uint32_t serial; uint8_t kind, pitch; float v; };   // kind: NoteSend::Kind
// A ring with many writers (the engine's threads) and one reader. A writer never waits and never gives way to the reader; a line
// is lost only when the ring is full, and then lost() says so, so that the reader can let every note go.
struct ToldQueue {
    static constexpr size_t kN = 1024;
    struct Cell { std::atomic<size_t> seq{0}; Told e{}; };
    std::array<Cell, kN> q; std::atomic<size_t> w{0}; size_t r = 0; std::mutex reader; std::atomic<bool> over{false};
    ToldQueue() { for (size_t i = 0; i < kN; i++) q[i].seq.store(i, std::memory_order_relaxed); }
};
inline ToldQueue& toldQueue() { static ToldQueue o; return o; }
inline void tell(const Told& e) {
    ToldQueue& o = toldQueue();
    size_t at = o.w.load(std::memory_order_relaxed);
    for (;;) {
        ToldQueue::Cell& c = o.q[at % ToldQueue::kN];
        const std::ptrdiff_t d = (std::ptrdiff_t)(c.seq.load(std::memory_order_acquire) - at);
        if (d == 0) { if (o.w.compare_exchange_weak(at, at + 1, std::memory_order_relaxed)) { c.e = e; c.seq.store(at + 1, std::memory_order_release); return; } }
        else if (d < 0) { o.over.store(true, std::memory_order_release); return; }
        else at = o.w.load(std::memory_order_relaxed);
    }
}
inline void told(std::vector<Told>& out) {
    ToldQueue& o = toldQueue(); std::lock_guard<std::mutex> l(o.reader);
    for (;;) {
        ToldQueue::Cell& c = o.q[o.r % ToldQueue::kN];
        if (c.seq.load(std::memory_order_acquire) != o.r + 1) return;
        out.push_back(c.e); c.seq.store(o.r + ToldQueue::kN, std::memory_order_release); o.r++;
    }
}
inline bool lost() { return toldQueue().over.exchange(false, std::memory_order_acquire); }

}  // namespace catchn
}  // namespace al
