// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A channel's loudness and true peak for the Mixer's level kinds "LUFS fast", "LUFS slow" and "True peak" (Ilja, 25 Dec 2026).
// Measured where the channel's peak and average are (after the fader and the pan), with the master's own filters
// (dsp/al_loudness.h), and only while the app asks for it: gLoudWant is 0 while the Mixer is closed or shows another kind,
// and then a channel costs nothing here. Nothing allocates, so it runs on the audio threads. It only reads the sound.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include "../../dsp/al_loudness.h"

namespace al {

enum LoudWant { LOUD_LUFS = 1, LOUD_TRUEPEAK = 2 };
inline std::atomic<int> gLoudWant{0};

struct ChannelLoudness {
    // Q frames as they leave the channel
    void add(const float* a, const float* b, int Q, double fs) {
        const int want = begin(fs);
        if (want & LOUD_LUFS) for (int i = 0; i < Q; i++) {
            const double l = hp_[0].run(sh_[0].run(a[i])), r = hp_[1].run(sh_[1].run(b[i]));
            acc_ += l * l + r * r;
            if (++accN_ >= blockN_) endBlock();
        }
        if (want & LOUD_TRUEPEAK) for (int i = 0; i < Q; i++) { tpL_ = std::max(tpL_, (float)tp_[0].push(a[i])); tpR_ = std::max(tpR_, (float)tp_[1].push(b[i])); }
    }
    // the channel was not rendered for this long (it sleeps, or the song stands): silence, so the readings fall as they should
    void silence(double seconds, double fs) {
        if (!(begin(fs) & LOUD_LUFS)) return;
        for (long n = std::lround(std::min(seconds, 4.0) * fs); n > 0;) {
            const long k = std::min(n, blockN_ - accN_);
            accN_ += k; n -= k;
            if (accN_ >= blockN_) endBlock();
        }
        for (int c = 0; c < 2; c++) { sh_[c].reset(); hp_[c].reset(); }
    }
    bool on() const { return had_ != 0; }
    double momentary() const { return over(4); }    // 400 ms
    double shortTerm() const { return over(30); }   // 3 s
    // the highest true peak since the last call
    void takePeak(float& l, float& r) { l = tpL_; r = tpR_; tpL_ = tpR_ = 0; }

private:
    static constexpr int RING = 30;                 // blocks of 100 ms
    int begin(double fs) {
        const int want = gLoudWant.load(std::memory_order_relaxed);
        if (want == had_ && fs == fs_) return want;
        if (fs != fs_ || ((want & LOUD_LUFS) && !(had_ & LOUD_LUFS))) {   // asked for just now: nothing of an earlier time
            for (int c = 0; c < 2; c++) dsp::kWeighting(fs, sh_[c], hp_[c]);
            blockN_ = std::max(1L, std::lround(fs * 0.1)); n_ = pos_ = 0; acc_ = 0; accN_ = 0;
        }
        if (fs != fs_ || ((want & LOUD_TRUEPEAK) && !(had_ & LOUD_TRUEPEAK))) { tp_[0].reset(); tp_[1].reset(); tpL_ = tpR_ = 0; }
        fs_ = fs; had_ = want;
        return want;
    }
    void endBlock() {
        ring_[pos_] = acc_ / (double)accN_; pos_ = (pos_ + 1) % RING; n_ = std::min(n_ + 1, RING);
        acc_ = 0; accN_ = 0;
        for (int c = 0; c < 2; c++) { sh_[c].flushState(); hp_[c].flushState(); }
    }
    double over(int k) const {                      // fewer blocks so far: what there is
        k = std::min(k, n_); if (!k) return dsp::kNoLoudness;
        double s = 0; for (int i = 1; i <= k; i++) s += ring_[(pos_ + RING - i) % RING];
        return dsp::energyToLufs(s / k);
    }
    dsp::Biquad sh_[2], hp_[2]; dsp::TruePeak tp_[2];
    double ring_[RING] = {}, acc_ = 0, fs_ = 0; long accN_ = 0, blockN_ = 4800; int n_ = 0, pos_ = 0, had_ = 0;
    float tpL_ = 0, tpR_ = 0;
};

}  // namespace al
