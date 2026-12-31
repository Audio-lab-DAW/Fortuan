// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The recording of a track with plug-ins that stands by for them (docs/native-ui/plugins.md, "Recordings that stand in"). The app
// records such a track while nothing plays and keeps the sound in the song; the scene names it ("rec" of a node). It is heard
//  - always, when one of its plug-ins is not on this computer;
//  - from the moment a plug-in's process ends or hangs, and until the plug-in is back and the notes that sounded then are over.
// Only while the song plays: keys played by hand have no recording. It stands for the sound up to one device of the track; the
// devices behind it (one that listens to another track, the track's own Gain and Width) go on as they are.
#pragma once
#include "../core/graph.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace al {
struct StandIn : Chain::Stand {
    std::shared_ptr<const std::vector<float>> L, R;   // from the song's first frame on
    float gain = 1;
    bool missing = false;                             // a plug-in is not here
    size_t at = 0;                                    // the slot of the chain it goes in front of
    std::vector<size_t> plugs;                        // the plug-ins among the slots before it
    int late = 0;                                     // what the track is late by there (BusGraph::planDelays)

    // the audio thread, before each quantum. rest: the track's clips stand still. again: the plug-in is back; until where its notes from before ring
    void next(long p, bool rest, bool failed) {
        pos = p; still = rest;
        if (failed) hold = -1; else if (was) hold = 0;   // 0: asks for the end (needEnd)
        was = failed;
        if (rest) { now = 0; hold = -1; }
    }
    bool needEnd() const { return hold == 0; }
    void end(long frames) { hold = std::max(1L, frames); }

    void mix(float* l, float* r, int n, bool& mono) override {
        const bool want = !still && (missing || was || hold > 0);
        if (hold > 0 && (hold -= n) <= 0) hold = -1;
        if (!want && now <= 0) { to = -1; return; }
        if (mono) { for (int i = 0; i < n; i++) r[i] = l[i]; mono = false; }
        const long p = pos - late; const float goal = want ? 1.f : 0.f;
        if (to < 0) { if (missing) now = 1; }            // the song starts here: nothing to fade from
        else if (to != p) { dl = lastL - get(*L, p) * gain; dr = lastR - get(*R, p) * gain; dn = kSoft; }   // a jump: no click
        const float step = was ? 1.f / 192 : 1.f / 1440;   // it takes over at once and gives back slowly
        for (int i = 0; i < n; i++) {
            float a = get(*L, p + i) * gain, b = get(*R, p + i) * gain;
            if (dn > 0) { const float k = (float)dn-- / kSoft; a += dl * k; b += dr * k; }
            now = goal > now ? std::min(goal, now + step) : std::max(goal, now - step);
            l[i] += (a - l[i]) * now; r[i] += (b - r[i]) * now; lastL = a; lastR = b;
        }
        to = p + n;
    }
    // a change of the song while it stands in: the new graph's one goes on where this one is
    void take(const StandIn& o) {
        pos = o.pos; hold = o.hold; to = o.to; still = o.still; was = o.was; now = o.now;
        lastL = o.lastL; lastR = o.lastR; dl = o.dl; dr = o.dr; dn = o.dn;
    }
    bool heard() const { return now > 0; }
private:
    static constexpr int kSoft = 128;
    static float get(const std::vector<float>& v, long i) { return i >= 0 && i < (long)v.size() ? v[(size_t)i] : 0.f; }
    long pos = 0, hold = -1, to = -1; bool still = true, was = false; float now = 0, lastL = 0, lastR = 0, dl = 0, dr = 0; int dn = 0;
};
}  // namespace al
