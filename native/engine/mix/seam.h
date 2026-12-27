// Where one sound is followed by another from one frame to the next while the song plays (an instrument exchanged, a device moved, a
// plug-in switched, a clip cut, a track gone): the step between the two is taken away over 10 ms and the bend over 64 frames, so nothing
// clicks. The new sound is there from the first frame on. Kept by the thread that renders; armed by the edit, with that thread off the graph (parts/scene.inc, stCarry).
#pragma once
#include <algorithm>
#include <cmath>

namespace al {

struct Seam {
    // what was heard last goes on being known; the next block meets something else
    void arm() { due_ = known_; }
    void take(const Seam& was) { *this = was; }
    // the step and the bend are known: how far the old sound lies above the new one at the last frame, and how much more it rises
    void begin(const float* step, const float* bend, double sr) {
        due_ = false; if (!known_) mono_ = false; len_ = left_ = std::max(kBend, (int)(0.01 * sr));
        for (int c = 0; c < 2; c++) { s_[c] = std::fabs(bend[c]) < kSteep ? bend[c] : 0.f; d_[c] = step[c] + s_[c]; }   // steeper: the sound is full of treble, which covers it
    }
    void forget() { known_ = due_ = false; left_ = 0; }
    // the block as it comes. mono: R holds nothing yet, the sound is L
    void run(float* L, float* R, int n, bool& mono, double sr) {
        if (due_) {
            due_ = false; const float* x[2] = {L, mono ? L : R}; bool step = false; float d[2], b[2];
            for (int c = 0; c < 2; c++) {
                const float before = last_[c] - prev_[c], after = n > 1 ? x[c][1] - x[c][0] : 0.f;
                step |= std::fabs(x[c][0] - last_[c]) > 2 * std::max(std::fabs(before), std::fabs(after)) + 1e-6f;   // the two do not meet by themselves
                d[c] = last_[c] - (x[c][0] - after); b[c] = before - after;
            }
            if (step) begin(d, b, sr);
        }
        if (left_ > 0) {
            if (mono && !mono_) { std::copy(L, L + n, R); mono = false; }   // the old sound had two sides: a mono one is panned at another level
            for (int i = 0; i < n && left_ > 0; i++, left_--) {
                const int at = len_ - left_; const float t = (float)left_ / (float)len_, k = t * t * (3 - 2 * t), u = std::max(0.f, 1.f - (float)at / kBend), m = (float)at * u * u;
                L[i] += d_[0] * k + s_[0] * m; if (!mono) R[i] += d_[1] * k + s_[1] * m;
            }
        }
        const float* r = mono ? L : R;
        if (n > 1) { prev_[0] = L[n - 2]; prev_[1] = r[n - 2]; } else { prev_[0] = last_[0]; prev_[1] = last_[1]; }
        last_[0] = L[n - 1]; last_[1] = r[n - 1]; known_ = true; if (left_ <= 0) mono_ = mono;
    }

private:
    static constexpr int kBend = 64; static constexpr float kSteep = .02f;
    float last_[2] = {}, prev_[2] = {}, d_[2] = {}, s_[2] = {};
    int left_ = 0, len_ = 1; bool due_ = false, known_ = false, mono_ = true;
};

}  // namespace al
