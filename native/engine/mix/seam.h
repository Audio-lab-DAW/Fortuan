// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Where one sound is followed by another from one frame to the next while the song plays (an instrument exchanged, a device moved, a
// plug-in switched, a clip cut, a track gone): the step between the two is taken away over 10 ms and the bend over 64 frames, so nothing
// clicks. The new sound is there from the first frame on. Kept by the thread that renders; armed by the edit, with that thread off the graph (parts/scene.inc, stCarry).
#pragma once
#include <algorithm>
#include <cmath>

namespace al {

// Whether a sound goes on by itself from the frame a[SEAM_N - 1] to b[0] (a recorded loop, a device that changes nothing there): neither a
// step nor a kink that is sharper than what the sound does in the frames around it.
constexpr int SEAM_N = 8;
inline bool seamMeets(const float* a, const float* b) {
    float v[2 * SEAM_N], at = 0, around = 0; std::copy(a, a + SEAM_N, v); std::copy(b, b + SEAM_N, v + SEAM_N);
    for (int i = 0; i + 2 < 2 * SEAM_N; i++) { const float c = std::fabs(v[i] - 2 * v[i + 1] + v[i + 2]); float& m = i == SEAM_N - 2 || i == SEAM_N - 1 ? at : around; m = std::max(m, c); }
    return at <= 2 * around + 1e-5f;
}

struct Seam {
    // what was heard last goes on being known; the next block meets something else
    void arm() { due_ = known_; }
    void take(const Seam& was) { *this = was; }
    // the step and the bend are known: how far the old sound lies above the new one at the last frame, and how much more it rises
    void begin(const float* step, const float* bend, double sr) {
        float more[2] = {}; if (left_ > 0) for (int c = 0; c < 2; c++) more[c] = rest(c);   // what an edit just before this one still takes away
        due_ = false; if (!known_) mono_ = false; len_ = left_ = std::max(kBend, (int)(0.01 * sr));
        for (int c = 0; c < 2; c++) { s_[c] = std::fabs(bend[c]) < kSteep ? bend[c] : 0.f; d_[c] = step[c] + s_[c] + more[c]; }   // steeper: the sound is full of treble, which covers it
    }
    void forget() { known_ = due_ = false; left_ = 0; }
    // the block as it comes. mono: R holds nothing yet, the sound is L
    void run(float* L, float* R, int n, bool& mono, double sr) {
        if (due_) {
            due_ = false; const float* x[2] = {L, mono ? L : R}; bool step = false; float d[2], b[2];
            for (int c = 0; c < 2; c++) {
                float now[SEAM_N]; for (int i = 0; i < SEAM_N; i++) now[i] = i < n ? x[c][i] : i > 1 ? 2 * now[i - 1] - now[i - 2] : x[c][0];
                const float *was = last_[c], before = was[SEAM_N - 1] - was[SEAM_N - 2], after = now[1] - now[0];
                step |= !seamMeets(was, now);
                d[c] = was[SEAM_N - 1] - (now[0] - after); b[c] = before - after;
            }
            if (step) { left_ = 0; begin(d, b, sr); }   // the last frames were heard with what the edit before took away
        }
        if (left_ > 0) {
            if (mono && !mono_) { std::copy(L, L + n, R); mono = false; }   // the old sound had two sides: a mono one is panned at another level
            for (int i = 0; i < n && left_ > 0; i++, left_--) { L[i] += rest(0); if (!mono) R[i] += rest(1); }
        }
        const float* r = mono ? L : R;
        const int k = std::min(n, SEAM_N); const float* y[2] = {L, r};
        for (int c = 0; c < 2; c++) { std::copy(last_[c] + k, last_[c] + SEAM_N, last_[c]); std::copy(y[c] + n - k, y[c] + n, last_[c] + SEAM_N - k); }
        known_ = true; mono_ = mono;
    }

private:
    float rest(int c) const {   // of the step and the bend, at this frame
        const int at = len_ - left_; const float t = (float)left_ / (float)len_, u = std::max(0.f, 1.f - (float)at / kBend);
        return d_[c] * (t * t * (3 - 2 * t)) + s_[c] * ((float)at * u * u);
    }
    static constexpr int kBend = 64; static constexpr float kSteep = .02f;
    float last_[2][SEAM_N] = {}, d_[2] = {}, s_[2] = {};   // the last frames heard; the step and the bend taken away
    int left_ = 0, len_ = 1; bool due_ = false, known_ = false, mono_ = true;
};

}  // namespace al
