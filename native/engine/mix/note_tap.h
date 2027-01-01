// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The notes one track's instrument just got, for the picture of that instrument in the app (its pads light up, its playhead runs).
// The threads that render (the device's, the playback path's) put them in, one UI thread takes them out: no lock, no allocation.
// Only the watched track of the graph that plays is written, so every other note costs one comparison, and exports write nothing.
#pragma once
#include "../core/magnet_learning.h"
#include <atomic>
#include <cstdint>
#include <string>

struct NoteTap {
    static constexpr uint32_t N = 256;
    std::atomic<uint32_t> want{0};      // the watched track (hash of its id), 0 = none
    std::atomic<uint32_t> w{0};
    std::atomic<uint64_t> ev[N] = {};   // turn << 32 | length in 10 ms << 16 | loudness 1..127 << 8 (0 = the key was let go) | pitch
    std::atomic<uint64_t> inputs[N] = {}; // turn << 32 | player, for live Magnet reports
    std::atomic<uint64_t> tracks[N] = {}; // turn << 32 | track, so a report can be discarded after switching watches
    static constexpr uint32_t correctedFlag = 0x4000, bypassFlag = 0x2000;
    static uint32_t hash(const std::string& s) {
        uint32_t h = 2166136261u;
        for (unsigned char c : s) h = (h ^ c) * 16777619u;
        return s.empty() ? 0 : h ? h : 1;
    }
    void put(uint32_t who, int pitch, double vel, double seconds) {
        if (!who || who != want.load(std::memory_order_relaxed)) return;
        const uint32_t k = w.fetch_add(1, std::memory_order_relaxed);
        const uint32_t v = vel > 0 ? (uint32_t)(1 + 126 * (vel < 1 ? vel : 1)) : 0;
        const uint32_t l = seconds > 0 ? (uint32_t)(seconds < 650 ? seconds * 100 + 1 : 65000) : 0;
        ev[k % N].store((uint64_t)(k + 1) << 32 | l << 16 | v << 8 | (uint32_t)(pitch & 127), std::memory_order_release);
    }
    void magnet(uint32_t who, int played, int heard, uint16_t guide,
                uint32_t player = 0, bool corrected = false, uint16_t gesture = 0) {
        if (heard < 0 || !who || who != want.load(std::memory_order_relaxed)) return;
        const uint32_t k = w.fetch_add(1, std::memory_order_relaxed);
        const uint64_t turn = (uint64_t)(k + 1) << 32;
        if (player) {
            inputs[k % N].store(turn | player, std::memory_order_relaxed);
            tracks[k % N].store(turn | who, std::memory_order_relaxed);
        }
        const uint32_t data = guide ? guide : corrected ? correctedFlag :
            gesture ? bypassFlag | (gesture & al::magnet::bypassGestureMask) : 0;
        ev[k % N].store(turn | data << 16 |
                        0x8000u | (uint32_t)played << 8 | (player ? 0x80u : 0) |
                        (uint32_t)heard, std::memory_order_release);
    }
};
inline NoteTap NOTE_TAP;
