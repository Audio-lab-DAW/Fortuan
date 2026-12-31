// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The song's time signatures and the loop it goes round, for the plug-ins (plug/vst3_nodes.cpp): in song beats (quarter notes).
// The scene lists the signatures ("sigs": [[beat, n, d], ...], each on a bar line, the first at 0); without them the song is in 4/4.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace al {

struct Bars {
    struct Sig { double beat = 0; int n = 4, d = 4; long bar = 0; double len() const { return n * 4.0 / d; } };
    std::vector<Sig> sigs{Sig()};            // written while the graph is made
    std::atomic<double> loopA{-1}, loopB{-1};   // B <= A: no loop. Written by the audio threads, both the same
    void add(double beat, int n, int d) {
        if (n < 1 || n > 64 || d < 1 || d > 64 || !(beat >= 0)) return;
        Sig s{beat, n, d, 0};
        if (beat <= sigs.back().beat) { s.bar = sigs.back().bar; sigs.back() = s; return; }
        s.bar = sigs.back().bar + std::max(1l, std::lround((beat - sigs.back().beat) / sigs.back().len())); sigs.push_back(s);
    }
    struct At { int n, d; double start; long bar; };   // the bar around a beat, its first beat and its number from 0
    At at(double beat) const {
        size_t i = sigs.size() - 1; while (i > 0 && sigs[i].beat > beat + 1e-9) i--;
        const Sig& s = sigs[i]; const double k = std::floor((beat - s.beat) / s.len() + 1e-9);
        return {s.n, s.d, s.beat + k * s.len(), s.bar + (long)k};
    }
    void loop(double a, double b) { loopA.store(a, std::memory_order_relaxed); loopB.store(b, std::memory_order_relaxed); }
};

}  // namespace al
