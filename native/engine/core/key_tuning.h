// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The song's own tuning (30 Dec 2026): where each key of the keyboard sounds. The scene (model/scene.h, tuneText) hands it to every
// instrument as "tun", whole numbers so that every computer reads the same:
//   "<key of the first note> <shift> <step 1> <step 2> ... <the step that starts again>"     all but the first in 1/1000 cent
// The first note's key stands where it always does (plus the shift); the keys above it take the steps one after the other, and the
// last step is where the row begins again (an octave: 1200000). No "tun": every key at 440 Hz x 2^((key - 69) / 12), to the bit.
// read() and at() allocate nothing: a playing instrument takes a new tuning on the audio thread.
#pragma once
#include <cmath>
#include <string>

namespace al {

struct KeyTuning {
    static constexpr int kMost = 128;      // steps
    bool on = false;
    double note[128] = {};                 // the key's place in half steps, 69 = 440 Hz
    int turn = 0;                          // moves when the tuning does

    // a key, or one an octave switch has moved off the keyboard: it goes on from the last one there
    double at(int key) const { return !on ? (double)key : key < 0 ? note[0] + key : key > 127 ? note[127] + (key - 127) : note[key]; }

    // false (and equal temperament): empty or not a tuning
    bool read(const std::string& s) {
        turn++; on = false;
        long long v[kMost + 2]; int n = 0; size_t i = 0;
        while (i < s.size()) {
            while (i < s.size() && s[i] == ' ') i++;
            if (i >= s.size()) break;
            bool neg = false; if (s[i] == '-') { neg = true; i++; }
            long long x = 0; int digits = 0;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') { if (++digits > 10) return false; x = x * 10 + (s[i++] - '0'); }
            if (!digits || n >= kMost + 2) return false;
            v[n++] = neg ? -x : x;
        }
        if (n < 3 || v[0] < 0 || v[0] > 127 || v[n - 1] <= 0) return false;
        const int root = (int)v[0], steps = n - 2;
        for (int k = 0; k < 128; k++) {
            const int d = k - root, turns = (d >= 0 ? d : d - steps + 1) / steps, in = d - turns * steps;
            const long long mc = v[1] + turns * v[n - 1] + (in ? v[1 + in] : 0);
            note[k] = std::fmin(std::fmax(root + (double)mc / 100000.0, -24.0), 151.0);
        }
        on = true; return true;
    }
};

}  // namespace al
