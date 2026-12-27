// A device that works in whole blocks of a fixed size (the Convolution reverb, user devices, script devices).
// The engine calls every device with whole quanta (128 frames), so the blocks run at once with nothing added. When a call is
// smaller or off the grid, the device holds one block from then on: the same sound, one block later, and addedLatency() says
// so for the delay compensation. Which of the two is decided by the first call.
#pragma once
#include <memory>
#include <vector>
#include "../../dsp/al_mix.h"
#include "device.h"

namespace al {
namespace shape {

struct GridDevice : Processor {
    RenderContext& ctx;
    unsigned sub;
    int mode = 0;   // 0 not decided, 1 on the grid, 2 holding a block
    // a device whose graph must run on whole render quanta (a feedback loop: task NB-N3h)
    GridDevice(RenderContext& c, unsigned block) : ctx(c), sub(std::max(1u, block)) {}
    bool worklet() const override { return false; }
    // one sub-block (sub frames, starting at grid frame `frame`), two channels, in place
    virtual void block(float* L, float* R, double frame) = 0;
    virtual void ensure() = 0;
    virtual bool keepsMono() const { return true; }
    int addedLatency() const override { return mode == 2 ? (int)sub : 0; }
    int maxAddedLatency() const override { return mode != 2 && ctx.quantum % (int)sub == 0 ? 0 : (int)sub; }
    bool wholeBlocks() const override { return true; }
    // the frame the next sub-block starts at, on the device's own clock: it starts where the song is and then only runs on.
    // What a device times against its blocks (a glide, a wait) is asked here, not of the song's place, which jumps.
    double now() const { return mode ? gridFrame_ : std::floor((double)ctx.currentFrame / sub) * sub; }

    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        NodeFloatState fz;   // Chromium's audio nodes run with denormals flushed
        ensure();
        const double f0 = ctx.currentFrame;
        if (!mode) {
            // Whole blocks run at once, with nothing added, wherever in the song they start: every track, group and return
            // calls its devices with whole quanta, so only a block of another size has to be held.
            mode = n % (int)sub == 0 ? 1 : 2;
            gridFrame_ = std::floor(f0 / sub) * sub;
            if (mode == 2) {   // the frames of the first sub-block before f0 are silence; the output starts sub later
                const int pre = (int)std::fmod(f0, (double)sub);
                inL_.assign(pre, 0.f); inR_.assign(pre, 0.f);
                outL_.assign(sub - pre, 0.f); outR_.assign(sub - pre, 0.f); outPos_ = 0;
            }
        }
        if (mode == 1 && n % (int)sub != 0) {
            // a part of a block after whole ones: hold a sub-block from here on (the latency changes once)
            mode = 2; lateSwitch_ = true;
            inL_.clear(); inR_.clear(); outL_.assign(sub, 0.f); outR_.assign(sub, 0.f); outPos_ = 0;
        }
        const bool mono = monoIn;
        if (mode == 1) {
            for (int done = 0; done < n; done += (int)sub) {
                std::copy(L + done, L + done + sub, oL + done);
                if (mono) std::copy(L + done, L + done + sub, oR + done); else std::copy(R + done, R + done + sub, oR + done);
                block(oL + done, oR + done, gridFrame_);
                gridFrame_ += sub;
            }
        } else {
            for (int i = 0; i < n; i++) {
                inL_.push_back(L[i]); inR_.push_back(mono ? L[i] : R[i]);
                if (inL_.size() == sub) {
                    bL_.assign(inL_.begin(), inL_.end()); bR_.assign(inR_.begin(), inR_.end());
                    block(bL_.data(), bR_.data(), gridFrame_);
                    gridFrame_ += sub;
                    outL_.insert(outL_.end(), bL_.begin(), bL_.end()); outR_.insert(outR_.end(), bR_.begin(), bR_.end());
                    inL_.clear(); inR_.clear();
                }
                oL[i] = outL_[outPos_]; oR[i] = outR_[outPos_]; outPos_++;
                if (outPos_ >= sub) { outL_.erase(outL_.begin(), outL_.begin() + outPos_); outR_.erase(outR_.begin(), outR_.begin() + outPos_); outPos_ = 0; }
            }
        }
        monoOut = mono && keepsMono();   // both channels were the same; a mono input stays mono, as in the browser
    }
    void flushTiny() override {}

protected:
    bool lateSwitch_ = false;
    std::vector<float> inL_, inR_, outL_, outR_, bL_, bR_;
    size_t outPos_ = 0;
    double gridFrame_ = 0;
};

// mkFxNode's wrapper: a GainNode for p.og, set only when it is 1e-4 or more away from 1
inline float ogGain(const Params& p) {
    const double v = js::pow(10, p.orNum("og", 0) / 20);
    return std::fabs(1.0 - v) > 1e-4 ? (float)v : 1.f;
}

}  // namespace shape
}  // namespace al
