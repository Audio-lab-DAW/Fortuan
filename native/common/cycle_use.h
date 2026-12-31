// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Core Audio calls a program one whole buffer (and the card's safety offset) before the sound is due, so that it may use all of that time.
// IOCycleUsage tells it how much is really needed: it then calls later, and a key that was pressed meanwhile is still in this block.
// Measured on Ilja's Mac mini (31 Dec 2026, tools/key-delay): at 128 samples and 44.1 kHz the way from the call to the sound is 3.98 ms, with a
// usage of 0.5 it is 2.53 ms; what is taken off is exactly (1 - usage) of a buffer, on every card of that Mac.
// Every change while the card runs costs one skip of its clock, a click if something sounds (measured: 20 changes, 20 skips). So:
// This decides the usage, four times a second: less than all only while somebody plays, never under 0.5, and changed only while it is quiet.
// While something sounds it changes for one reason: a second dropout, and then to all of the time. After dropouts it stays there: for two
// minutes, then longer; after the third time until another card is opened.
#pragma once
#include <algorithm>
#include <cstdint>

namespace al {
struct CycleUse {
    static constexpr double LEAST = .5;
    static constexpr int64_t SEC = 1000000000LL, SETTLE = 2 * SEC;
    double use = 1, held = 0; int64_t calm = 0, since = 0; uint64_t drops = 0; int fails = 0, missed = 0; bool seen = false;
    void reset() { *this = CycleUse(); }
    // busy: the longest callback since the last call, as a part of a buffer. dropsNow: the card's count of missed turns. quiet: nothing sounds
    double next(int64_t now, bool wanted, double busy, uint64_t dropsNow, bool quiet) {
        if (!seen || dropsNow < drops || now - since < SEC) { drops = dropsNow; seen = true; }   // a change's own skip is no dropout
        missed += (int)std::min<uint64_t>(dropsNow - drops, 1000); drops = dropsNow;
        if (use >= 1) missed = 0;
        held = std::max(busy, held * .98);                       // half of a peak is forgotten in 9 s
        if (use < 1 && missed && (quiet || missed > 1)) { fails++; missed = 0; calm = now + 60 * SEC * (1LL << fails); since = now; return use = 1; }
        const double need = held * 1.5 + .2, to = !wanted || fails >= 3 || now < calm ? 1 : need <= LEAST ? LEAST : need <= .75 ? .75 : 1;
        if (quiet && (to > use || (to < use && now - since >= SETTLE))) { use = to; since = now; }
        return use;
    }
};
}  // namespace al
