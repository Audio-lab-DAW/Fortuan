// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include <chrono>
#include <cstdint>

namespace al {

// Beat and instantaneous tempo at a block boundary. ns uses steady_clock, in nanoseconds.
// For Shapeshift it is the requested output block time, before device latency.
// A queued transport quantum is stamped when rendered, before it enters the playback queue.
struct PerformedClock {
    double beat = 0, bpm = 120;
    int64_t ns = 0;
    bool rolling = false;

    static int64_t nowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    PerformedClock atFrame(int offset, double rate) const {
        PerformedClock c = *this;
        const double seconds = offset / rate;
        c.beat += seconds * bpm / 60;
        c.ns += static_cast<int64_t>(seconds * 1e9);
        return c;
    }
};

}  // namespace al
