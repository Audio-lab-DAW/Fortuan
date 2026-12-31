// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A sound that breaks off is carried on for a moment (the dropout shield, thalamus/parts/shield.inc): the way phone calls hide a
// lost packet, for music and in stereo. From the last sound it takes the stretch that is most like the very end of it, and goes
// round in it: first as loud as it was, then away. When the real sound is back the two are crossfaded.
// No memory is taken and nothing waits: made for the sound card's own thread. About 30 microseconds for start().
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace al {

class CarryOn {
public:
    static constexpr double PAST = 0.056;   // seconds of sound that start() wants to see
    static constexpr double FULL = 0.012, GONE = 0.060;   // as loud as it was until FULL, silent from GONE on
    void make(double maxRate) {
        const size_t n = (size_t)std::ceil(maxRate * PAST) + 64;
        for (auto& c : cyc_) c.assign(n, 0.f);
        low_.assign(4096, 0.f); sum_.assign(4097, 0.0);
    }
    static int past(double rate) { return (int)(rate * PAST); }
    // L, R: the last n frames of the sound, the newest one last
    void start(const float* L, const float* R, int n, double rate) {
        at_ = 0; lag_ = 0; rate_ = rate; jump_[0] = jump_[1] = 0.f; soft_ = std::max(8, (int)(rate * 0.0015));
        const int tpl = (int)(rate * 0.008), least = std::max(soft_ + 1, (int)(rate * 0.0025)), room = std::min(n, (int)cyc_[0].size());
        if (room < tpl + least + soft_ + 8) return;
        float pk = 0; for (int i = n - tpl; i < n; i++) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        if (pk < 1e-6f) return;   // it was silent: silence goes on
        const int most = room - tpl - soft_ - 2;
        // first roughly, at about 12 kHz, then to the frame
        const int D = std::max(1, (int)std::lround(rate / 12000)), N = std::min((int)low_.size(), room / D), T = tpl / D;
        for (int k = 0; k < N; k++) { float s = 0; const int a = n - (N - k) * D; for (int j = 0; j < D; j++) s += L[a + j] + R[a + j]; low_[(size_t)k] = s; }
        sum_[0] = 0; for (int k = 0; k < N; k++) sum_[(size_t)k + 1] = sum_[(size_t)k] + (double)low_[(size_t)k] * low_[(size_t)k];
        const float* e = low_.data() + (N - T); const double eT = sum_[(size_t)N] - sum_[(size_t)(N - T)];
        double best = -2; int at = least;
        for (int g = (least + D - 1) / D; g * D <= most && N - T - g >= 0; g++) {
            const float* x = e - g; float c[4] = {}; int i = 0;
            for (; i + 4 <= T; i += 4) for (int j = 0; j < 4; j++) c[j] += e[i + j] * x[i + j];
            double s = (double)c[0] + c[1] + c[2] + c[3]; for (; i < T; i++) s += e[i] * x[i];
            const double en = sum_[(size_t)(N - g)] - sum_[(size_t)(N - T - g)], q = s / std::sqrt(eT * en + 1e-12);
            if (q > best) { best = q; at = g * D; }
        }
        double fine = -2; int lag = at;
        for (int g = std::max(least, at - D); g <= std::min(most, at + D); g++) {
            double s = 0, en = 1e-12;
            for (int i = n - tpl; i < n; i++) { const double a = (double)L[i] + R[i], b = (double)L[i - g] + R[i - g]; s += a * b; en += b * b; }
            const double q = s / std::sqrt(en); if (q > fine) { fine = q; lag = g; }
        }
        lag_ = lag; like_ = (float)best;
        const float* in[2] = {L, R};
        for (int c = 0; c < 2; c++) {
            const float* x = in[c] + n - lag; float* y = cyc_[c].data();
            std::memcpy(y, x, sizeof(float) * (size_t)lag);
            for (int i = 0; i < soft_; i++) {   // the end of the round leads into its beginning
                const float k = (float)(i + 1) / soft_; const int j = lag - soft_ + i; y[j] += (x[j - lag] - y[j]) * k;
            }
            jump_[c] = in[c][n - 1] - x[-1];    // where the sound stood, and where the round begins
        }
    }
    void next(float* L, float* R, int n) {   // the next n frames
        if (!lag_) { std::fill(L, L + n, 0.f); std::fill(R, R + n, 0.f); at_ += n; return; }
        const double full = FULL * rate_, gone = GONE * rate_;
        for (int i = 0; i < n; i++, at_++) {
            const int k = (int)(at_ % lag_);
            const float g = at_ <= full ? 1.f : at_ >= gone ? 0.f : (float)(0.5 + 0.5 * std::cos((at_ - full) / (gone - full) * 3.141592653589793));
            const float j = at_ < soft_ ? 0.5f + 0.5f * std::cos((float)(at_ + 1) / (soft_ + 1) * 3.14159265f) : 0.f;
            L[i] = (cyc_[0][(size_t)k] + jump_[0] * j) * g; R[i] = (cyc_[1][(size_t)k] + jump_[1] * j) * g;
        }
    }
    int lag() const { return lag_; }
    float like() const { return like_; }
private:
    std::vector<float> cyc_[2], low_; std::vector<double> sum_;
    long long at_ = 0; int lag_ = 0, soft_ = 8; double rate_ = 48000; float jump_[2] = {}, like_ = 0;
};

}  // namespace al
