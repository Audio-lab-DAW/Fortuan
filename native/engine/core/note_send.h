// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Notes a device hands to another track's instrument (Catch, "Plays"). The device writes while it runs, the graph reads at the
// start of that track's block: the source renders first (the graph ties the two as it ties a sidechain), so nothing waits.
#pragma once
#include <atomic>
#include <cstdint>
#include <string_view>

namespace al {

struct NoteSend {
    enum Kind : uint8_t { Off, On, Bend };          // Bend: v in semitones, for the one note that sounds
    struct Ev { uint8_t kind, pitch; float v; };
    static uint64_t key(std::string_view id) { uint64_t h = 1469598103934665603ull; for (char c : id) h = (h ^ (uint8_t)c) * 1099511628211ull; return id.empty() ? 0 : h; }
    static uint32_t next() { static std::atomic<uint32_t> n{0}; return ++n; }
    std::atomic<uint64_t> to{0};                    // key() of the track that is played, 0: none
    const uint32_t serial = next();                 // which device a sounding note came from
    std::atomic<bool> over{false};                  // nobody took them and one was lost: the reader lets this device's notes go
    std::atomic<bool> lost{false};                  // the graph: the track to play is gone or has no instrument
    static constexpr uint32_t kRing = 256;
    Ev ring[kRing] = {}; std::atomic<uint32_t> w{0}, r{0};
    void push(Ev e) { const uint32_t at = w.load(std::memory_order_relaxed); if (at - r.load(std::memory_order_acquire) >= kRing) { over.store(true, std::memory_order_release); return; } ring[at % kRing] = e; w.store(at + 1, std::memory_order_release); }
    bool pop(Ev& e) { const uint32_t at = r.load(std::memory_order_relaxed); if (at == w.load(std::memory_order_acquire)) return false; e = ring[at % kRing]; r.store(at + 1, std::memory_order_release); return true; }
};

}  // namespace al
