// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Kick designer (preset "kick"), native (task NB2). The hit itself is NB-N3j's port of the app's kickRender
// (engine/core/inst_kick.h), kept as it is; this file plays it: one hit per note at velocity x Level, the hit
// before it choked in 4 ms, key tracking (Key track on: the hit follows the note, C1 = 36 is the set pitch).
// task NB (H20): Level glides on the sounding hit (5 ms); a sound knob turned while a hit sounds renders the new hit
// and crossfades the sounding one into it at the same place (6 ms, at most every 25 ms while a knob keeps moving).
// While the song plays the new hit is made beside the sound (aside.h: a two-second kick takes 12 ms, a block lasts 3); a note
// that comes before it is done starts with the hit there is (of another key: read faster or slower) and goes over into the new one.
// task NB (SND-8a, 8b): the hit is now kick_hit.h's second version (4x, ADAA drive, the "zap" click, drawn curves "pc"/"ac").
#include "../engine/core/aside.h"
#include "../engine/core/shelf.h"
#include "hits.h"
#include "inst_dsp.h"
#include "instrument.h"

namespace al {
namespace inst {

class Kick : public Instrument {
public:
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = {
            {"tune", "Pitch", "note", 21, 45, 30}, {"start", "Punch", "Hz", 80, 4000, 900}, {"sweep", "Sweep", "s", .008, .3, .045},
            {"bend", "Curve", "%", 0, 100, 55}, {"len", "Length", "s", .08, 2, .32}, {"tail", "Body", "%", 0, 100, 35},
            {"click", "Click", "%", 0, 100, 40}, {"drive", "Drive", "%", 0, 100, 20}, {"gain", "Level", "x%", 0, 1, .9},
            {"kt", "Key track", "on", 0, 1, 0, false}};
        return P;
    }
    ~Kick() override { aside_.close(); }
    void setLive(bool on) override { aside_.open(on); }
    void setText(const std::string& key, const std::string& v) override {
        if (key == "ctype") { ctype_ = v; dirty_ = true; }
    }
    void setJson(const JValue& o) override {   // control side: render the hit now
        pc_ = curveFrom(o["pc"]); ac_ = curveFrom(o["ac"]);   // task NB (SND-8b): the drawn curves; missing = the dots
        Instrument::setJson(o); rebuild();
    }

protected:
    void reset() override { hp_.clear(); rebuild(); gS_.init(5, sr_); gS_.snap(p("gain")); morph_ = false; since_ = 1L << 30; }
    void settle() override { gS_.snap(p("gain")); morph_ = false; }
    void changed(const std::string& key) override { if (key != "gain") { dirty_ = true; morph_ = true; } else gS_.t = p("gain"); }
    void onNoteOn(int pitch, double vel) override {
        pitch_ = pitch;
        const double tr = p("kt") >= .5 ? pitch - 36 : 0;
        double rate = 1; const Hit& h = hitFor((int)tr, rate);
        hp_.start(h, vel, vel, (int)(.004 * sr_), -1, rate);   // x Level at the output (it glides)
        morph_ = false;
    }
    void onNoteOff(int) override {}   // a hit plays to its end
    void onAllOff() override { for (auto& x : hp_.v) if (x.on && !x.fade) { x.fade = x.fadeN = (int)(.005 * sr_); } }
    void renderSpan(float* L, float* R, int n) override {
        for (int i = 0; i < n; i++) L[i] = R[i] = 0;
        if (aside_.live()) follow();
        else if (morph_ && since_ >= (long)(.025 * sr_)) {
            morph_ = false;
            if (hp_.active()) { double rate = 1; hp_.morph(hitFor(p("kt") >= .5 ? pitch_ - 36 : 0, rate), (int)(.006 * sr_)); since_ = 0; }
        }
        since_ += n;
        hp_.add(L, R, n);
        for (int i = 0; i < n; i++) { const double g = gS_.tick(); L[i] = (float)(L[i] * g); R[i] = (float)(R[i] * g); }
    }

private:
    void put(kick::KickParams& k) const {   // written over what was there: equal sizes take no memory
        k.tune = p("tune"); k.start = p("start"); k.sweep = p("sweep"); k.bend = p("bend"); k.len = p("len");
        k.tail = p("tail"); k.click = p("click"); k.drive = p("drive"); k.ctype = ctype_; k.kt = p("kt") >= .5; k.gain = p("gain");
        k.pc = pc_; k.ac = ac_;
    }
    static constexpr int kKeys = 256;
    static int at(int tr) { return std::max(0, std::min(kKeys - 1, tr + kKeys / 2)); }
    Hit make(const kick::KickParams& k, double sr, int tr) { Hit h = renderKickHit(k, sr, tr); keep_.add(h); return h; }
    void clear() { for (Hit& h : cache_) h.reset(); }
    void rebuild() { clear(); kick::KickParams k; put(k); cache_[at(0)] = make(k, sr_, 0); dirty_ = miss_ = false; aside_.prime([&](Want& w) { put(w.k); }); }
    struct Want { kick::KickParams k; double sr = 48000; int tr = 0; bool anew = false; };
    struct Made { Hit h; int tr = 0; bool anew = false; };   // anew: the sound changed, the hits of the other keys are old too
    // the song plays: the newest hit is taken when it is done, the next one asked for (a knob that moves: at most every 25 ms)
    void follow() {
        const int tr = p("kt") >= .5 ? pitch_ - 36 : 0;
        if (std::unique_ptr<Made> m = aside_.take()) {
            if (m->anew) clear();
            cache_[at(m->tr)] = m->h;
            if (m->tr == tr) { if (hp_.active()) hp_.morph(m->h, (int)(.006 * sr_)); } else if (!cache_[at(tr)]) miss_ = true;   // another key since
            aside_.drop(std::move(m));
        }
        const bool knob = dirty_ && since_ >= (long)(.025 * sr_);
        if ((knob || (miss_ && !dirty_)) && aside_.ask([&](Want& w) { put(w.k); w.sr = sr_; w.tr = tr; w.anew = knob; })) { if (knob) { dirty_ = false; since_ = 0; } miss_ = false; }
    }
    // the hit of a key; while the song plays one that is not there yet is asked for, and the nearest one stands in at that key's speed
    const Hit& hitFor(int tr, double& rate) {
        if (dirty_ && !aside_.live()) { clear(); dirty_ = false; }   // settings moved one by one (automation): render on the next note
        const int k = at(tr);
        if (cache_[k]) return cache_[k];
        if (aside_.live()) for (int d = 1; d < kKeys; d++) for (int o : {k - d, k + d})
            if (o >= 0 && o < kKeys && cache_[o]) { miss_ = true; rate = std::exp2((k - o) / 12.); return cache_[o]; }
        kick::KickParams q; put(q);
        return cache_[k] = make(q, sr_, tr);
    }
    std::string ctype_ = "tick";
    std::vector<std::pair<double, double>> pc_, ac_;
    Hit cache_[kKeys]; Keep keep_;   // by key; what was made is let go beside the sound
    bool dirty_ = true, miss_ = false, morph_ = false;
    int pitch_ = 36;
    long since_ = 1L << 30;
    dsp::Smooth gS_;
    HitPlayer hp_;
    Slot<Want, Made> aside_{[this](const Want& w) { return std::unique_ptr<Made>(new Made{make(w.k, w.sr, w.tr), w.tr, w.anew}); }};
};

REGISTER_AL_INSTRUMENT("kick", Kick);

}  // namespace inst
}  // namespace al
