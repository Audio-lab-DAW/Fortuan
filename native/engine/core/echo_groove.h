// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Swing and Lean for the echoes with one simple loop (Echo delay, Timeless Delay), 27 Dec 2026.
//
// Lean moves the whole row of echoes by the same time, up to a quarter of a beat later (+) or earlier (-). Swing moves every second
// echo by up to a third of the echo's time (100 %: a triplet). The loop itself always runs at exactly the time that is set, so
// the row stays on the grid however long it is: only what is heard is moved, on short lines behind the loop's filters.
//   loop line, read `ahead` early -> filters -> after-line -> back into the loop (`ahead` late: at the time that is set)
//                                                         -> heard (`ahead` + the shift late)
// Which echo is a second one: in Ping-pong the right line holds only those. Otherwise the loop gets a second pair of lines while
// Swing is on: the first pair feeds the second, the second the first. At Swing 0 the first feeds itself again and the second
// runs out, so switching is not heard. At 0 and settled the device takes its old way, untouched.
#pragma once
#include "../../dsp/al_dsp.h"

namespace al {

struct EchoGroove {
    dsp::DelayLine after[4];   // behind the filters: first pair left, right; second pair left, right
    struct Shift {   // two smoothers in a row: it sets off and arrives without a jump in speed, which would tick
        dsp::Smoother a, b; double v = 0, target = 0;
        void setTime(double ms, double sr) { a.setTime(ms, sr); b.setTime(ms, sr); }
        void set(double x) { target = x; a.set(x); }
        void snap(double x) { a.snap(x); b.snap(x); v = target = x; }
        void tick() { if (v == target) return; b.set(a.tick()); v = b.tick(); if (std::fabs(v - target) < 1e-4 && std::fabs(a.v - target) < 1e-4) snap(target); }
    } odd, even, second;   // the shifts (frames); how much of the first pair feeds the second
    double ahead = 0, most = 0, least = 0; long left = 0, all = 0; bool on = false, fresh = true;

    void init(double sr, size_t line) {   // line: how many frames a loop line holds; so long the second pair runs on, till it is empty
        all = (long)line;
        for (auto& a : after) a.allocate((size_t)(sr * 1.34));
        most = 1.3 * sr; least = .008 * sr;
        odd.setTime(35, sr); even.setTime(35, sr); second.setTime(6, sr);
    }
    // once a block: swing and lean -1..1, the echo's time and a beat in frames
    void set(double swing, double lean, double time, double beat, bool ping) {
        const double early = -std::max(0.0, std::min(time - least, most));
        auto to = [&](double x) { return std::round(dsp::clampd(x, early, most)); };   // whole frames: a settled shift costs no highs
        const double l = lean * .25 * beat;
        odd.set(to(l)); even.set(to(l + swing * time / 3)); second.set(swing != 0 && !ping ? 1 : 0);
        if (fresh) { odd.snap(odd.target); even.snap(even.target); second.snap(second.target); fresh = false; }
        const bool wants = swing != 0 || lean != 0;
        if (wants || odd.v != 0 || even.v != 0 || second.v != 0) { on = true; left = all; }
    }
    // once a frame while `on`, before the lines are read; `time`: the loop's time now
    void tick(double time) {
        odd.tick(); even.tick(); second.tick();
        ahead = std::max(0.0, std::min(-std::min(odd.v, even.v), time - least));
        if (odd.v == 0 && even.v == 0 && second.v == 0 && --left <= 0) on = false;
    }
    double back(int k) const { return after[k].read(1 + ahead); }
    double heard(int k, double shift) const { return after[k].read(std::max(1.0, 1 + ahead + shift)); }
};

}  // namespace al
