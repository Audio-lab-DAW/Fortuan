// SPDX-License-Identifier: GPL-3.0-or-later
// Keys ('keybd', 30 Dec 2026, Ilja's idea 9): four old stage keyboards in one light instrument. Own code, own models, nothing sampled.
//   organ   91 wheels that turn all the time, as in a drawbar organ: a key closes nine contacts, each a moment apart, and that is the
//           click; the percussion sounds only on a key struck when none was down; the lowest and highest wheels fold back an octave.
//   epiano  a struck tine (or reed) in front of a pickup. The pickup bends the wave, more the harder you play: that is the bark.
//   clav    a string struck near its end, heard by two pickups. Up to 28 tones, each fading at its own speed.
//   tape    one strip of tape for every key: strings, a choir or a flute, with a little wow, and the tape can run out after 8 s.
// All of them go through one drive, one tone, a sway (tremolo from side to side) and a turning speaker.
//
// Light: only the wheels that sound are turned, a tone is a complex number times another, and nothing at all runs while it rests.
// The settings are read every 16 samples counted from the first key, so the sound does not depend on the block size.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "instrument.h"

namespace al {
namespace inst {
namespace {

constexpr double TAU = 6.283185307179586;
constexpr int kWheels = 91, kLow = 24, kVoices = 16, kTones = 28, kCt = 16;   // wheel i sounds note kLow + i (32.7 Hz up)
constexpr int kFoot[9] = {-12, 7, 0, 12, 19, 24, 28, 31, 36};                 // the nine drawbars, in semitones from the key
enum Kind { ORGAN, EPIANO, CLAV, TAPE };
enum { D1, D2, D3, D4, D5, D6, D7, D8, D9, PERC, CLICK, VDEP, BELL, BARK, RINGS, MUTE, BITE, AGE, ATT, REL, TONE, DRIVE, SWAY, SRATE, TURN, VSENS, WIDTH, TUNE, FINE, GAIN, kN };

double hash(int a, int b) { uint32_t h = (uint32_t)a * 2654435761u ^ (uint32_t)(b + 17) * 40503u * 65537u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return h / 4294967296.0; }

struct Svf {   // one filter, its three outputs
    double a1 = 1, a2 = 0, a3 = 0, k = 1, s1 = 0, s2 = 0, lp = 0, bp = 0;
    void set(double f, double q, double sr) { const double g = std::tan(TAU / 2 * std::min(.46, f / sr)); k = 1 / q; a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    void tick(double x) { const double v3 = x - s2; bp = a1 * s1 + a2 * v3; lp = s2 + a2 * s1 + a3 * v3; s1 = 2 * bp - s1; s2 = 2 * lp - s2; }
    void clear() { s1 = s2 = lp = bp = 0; }
};
struct Line {   // a short delay read between its samples
    static constexpr int N = 1024;
    double b[N]; int w = 0;
    void clear() { std::memset(b, 0, sizeof b); w = 0; }
    void put(double x) { b[w = (w + 1) & (N - 1)] = x; }
    double at(double d) const { const int i = (int)d; const double f = d - i; const double a = b[(w - i) & (N - 1)], c = b[(w - i - 1) & (N - 1)]; return a + (c - a) * f; }
};
struct Warm {   // tanh without the mirror tones: the slope of its integral between two samples
    double x1 = 0, f1 = 0;
    static double in(double x) { const double a = std::fabs(x); return a + std::log1p(std::exp(-2 * a)) - .6931471805599453; }
    double tick(double x) { const double f = in(x), d = x - x1, y = std::fabs(d) > 1e-4 ? (f - f1) / d : std::tanh(.5 * (x + x1)); x1 = x; f1 = f; return y; }
    void clear() { x1 = f1 = 0; }
};
double saw(double t, double dt) { double y = 2 * t - 1; if (t < dt) { const double q = t / dt; y -= q + q - q * q - 1; } else if (t > 1 - dt) { const double q = (t - 1) / dt; y -= q * q + q + q + 1; } return y; }

struct Peak { double f, q, g; };
constexpr Peak kReel[2][4] = {{{420, 1.1, .8}, {1150, 1.6, .75}, {2700, 1.4, .7}, {5200, 1.2, .35}},     // strings: the body of a small section
                              {{680, 6, 1}, {1100, 7, .55}, {2650, 9, .28}, {3500, 9, .16}}};            // a choir singing Ah

class Keys : public Instrument {
public:
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = {
            {"d1", "16", "", 0, 8, 8}, {"d2", "5 1/3", "", 0, 8, 6}, {"d3", "8", "", 0, 8, 8}, {"d4", "4", "", 0, 8, 4}, {"d5", "2 2/3", "", 0, 8, 0}, {"d6", "2", "", 0, 8, 0},
            {"d7", "1 3/5", "", 0, 8, 0}, {"d8", "1 1/3", "", 0, 8, 0}, {"d9", "1", "", 0, 8, 0},
            {"perc", "Percussion", "%", 0, 100, 0}, {"click", "Click", "%", 0, 100, 35}, {"vdep", "Vibrato", "%", 0, 100, 0},
            {"bell", "Bell", "%", 0, 100, 40}, {"bark", "Bark", "%", 0, 100, 40}, {"ring", "Ring", "%", 0, 100, 60},
            {"mute", "Mute", "%", 0, 100, 0}, {"bite", "Bite", "%", 0, 100, 55}, {"age", "Age", "%", 0, 100, 30}, {"att", "Attack", "s", .002, 1, .05}, {"rel", "Release", "s", .01, 3, .08},
            {"tone", "Tone", "%", 0, 100, 80}, {"drive", "Drive", "%", 0, 100, 10}, {"sway", "Sway", "%", 0, 100, 0}, {"srate", "Sway speed", "Hz", .1, 12, 5}, {"turn", "Turning", "%", 0, 100, 70},
            {"vsens", "Velocity", "%", 0, 100, 70}, {"width", "Width", "%", 0, 100, 70}, {"tune", "Tune", "st", -24, 24, 0}, {"fine", "Fine", "ct", -100, 100, 0}, {"gain", "Volume", "dB", -24, 12, 0}};
        return P;
    }
    Keys() { for (const ParamInfo& q : params()) vals_[q.key] = q.def; const auto& P = params(); for (int i = 0; i < kN; i++) d_[i] = dial(P[(size_t)i]); }
    void setText(const std::string& key, const std::string& v) override {
        if (key == "kind") kind_ = v == "epiano" ? EPIANO : v == "clav" ? CLAV : v == "tape" ? TAPE : ORGAN;
        else if (key == "pt") third_ = v == "3";
        else if (key == "vc") chorus_ = v == "chorus";
        else if (key == "ep") reed_ = v == "reed";
        else if (key == "pick") pick_ = v == "neck" ? 0 : v == "bridge" ? 1 : v == "against" ? 3 : 2;
        else if (key == "reel") reel_ = v == "choir" ? 1 : v == "flute" ? 2 : 0;
        else if (key == "spin") spin_ = v == "slow" ? 1 : v == "fast" ? 2 : 0;
        else if (key == "ends") ends_ = v == "true" || v == "1";
    }
    bool liveText(const std::string& key, const std::string&) const override {
        for (const char* k : {"kind", "pt", "vc", "ep", "pick", "reel", "spin", "ends"}) if (key == k) return true;
        return false;
    }
    void follow(const Instrument& main) override {
        const Keys& m = static_cast<const Keys&>(main);
        kind_ = m.kind_; third_ = m.third_; chorus_ = m.chorus_; reed_ = m.reed_; pick_ = m.pick_; reel_ = m.reel_; spin_ = m.spin_; ends_ = m.ends_;
    }
    // with the speaker turning, the mod wheel's upper half makes it fast, as the lever on an organ does
    bool control(int kind, int num, double v) override { if (kind == 1 && num == 1 && spin_) { lever_ = v >= .5; return true; } return Instrument::control(kind, num, v); }
    int drRead(float* o, uint32_t& seq) const override { if (!seq_) return 0; seq = seq_; std::memcpy(o, dr_, sizeof dr_); return kSay; }

protected:
    static constexpr int kSay = 14;   // the speaker's angle and speed, then the 12 loudest keys (pitch + how loud, below 1)
    bool leans() const override { return true; }   // a pickup's bent wave sits beside zero
    void setExtra(const std::string& key, double v) override { if (key == "ends") ends_ = v >= .5; }
    void reset() override { pitchModReset(); lever_ = false; seq_ = 0; rest(); }
    void changed(const std::string&) override {}

    void onNoteOn(int pitch, double vel) override {
        if (!awake_) { rest(); awake_ = true; }
        int down = 0; for (const V& v : v_) down += v.on && v.held;
        for (V& v : v_) if (v.on && v.held && v.pitch == pitch) v.held = false;
        V* s = nullptr; for (V& v : v_) if (!v.on) { s = &v; break; }
        if (!s) { s = &v_[0]; for (V& v : v_) if ((!v.held && s->held) || (v.held == s->held && v.age > s->age)) s = &v; cut_ += (s->lastL + s->lastR) * .5; }
        *s = V(); s->on = s->held = true; s->pitch = pitch; s->vel = std::min(1.2, vel); s->kind = kind_; s->num = ++count_;
        if (kind_ == ORGAN) { if (!down) { pe_ = 1; } wire(*s); }
        else strike(*s);
        quiet_ = 0;
    }
    void onNoteOff(int pitch) override { for (V& v : v_) if (v.on && v.held && v.pitch == pitch) { v.held = false; letGo(v); } }
    void onAllOff() override { for (V& v : v_) if (v.on && v.held) { v.held = false; letGo(v); } }

    void renderSpan(float* L, float* R, int n) override {
        if (!awake_) { for (int i = 0; i < n; i++) { L[i] = R[i] = 0; pitchMod(sr_); } return; }
        for (int i = 0; i < n; i++) {
            pm_ = pitchMod(sr_);
            if (ct_++ % kCt == 0) control();
            double l = 0, r = 0;
            if (nWheel_) l = r = wheels();
            for (V& v : v_) if (v.on && v.kind != ORGAN) voice(v, l, r);
            if (std::fabs(cut_) > 1e-9) { l += cut_; r += cut_; cut_ *= cutC_; }   // a voice that was taken fades from where it stood
            finish(l, r);
            L[i] = (float)l; R[i] = (float)r;
            quiet_ = std::fabs(l) + std::fabs(r) < 1e-6 ? quiet_ + 1 : 0;
        }
        if (quiet_ > (long)(.25 * sr_)) { for (const V& v : v_) if (v.on) return; rest(); }
    }

private:
    struct V {
        bool on = false, held = false, over = false;
        int pitch = 0, kind = 0, tones = 0; long age = 0; uint32_t num = 0;
        double vel = 0, env = 0, rel = 1, pmWas = 0, lastL = 0, lastR = 0, thump = 0, amp = 1;
        double re[kTones] = {}, im[kTones] = {}, cr[kTones] = {}, ci[kTones] = {}, w[kTones] = {}, fade[kTones] = {};
        double ph[3] = {}, dt[3] = {}, wow = 0;
        int wheel[9] = {};   // the organ's, one for each drawbar
    };
    double k(int i) const { return *d_[i]; }
    double hz(int pitch) const { return 440 * std::exp2((tuned(pitch) - 69 + k(TUNE) + k(FINE) / 100) / 12); }

    void rest() {
        awake_ = false; for (V& v : v_) v = V();
        for (int i = 0; i < kWheels; i++) { wre_[i] = std::cos(TAU * hash(i, 3)); wim_[i] = std::sin(TAU * hash(i, 3)); wa_[i] = wt_[i] = 0; }
        nWheel_ = 0; pe_ = 0; ct_ = 0; quiet_ = 0; cut_ = 0; cutC_ = std::exp(-1 / (.002 * sr_)); noise_ = 0x2545F491u; count_ = 0;
        scan_.clear(); horn_[0].clear(); drum_[0].clear(); scanPh_ = 0; swayPh_ = 0; hp_ = dp_ = 0; split_[0].clear(); split_[1].clear();
        for (auto& c : body_) for (Svf& f : c) f.clear();
        for (Svf& f : dark_) f.clear(); for (Svf& f : toneF_) f.clear(); for (Warm& w : warm_) w.clear();
        const double sp = spin_ == 0 ? 0 : fast() ? 1 : 0; hs_ = .8 + 5.9 * sp; ds_ = .7 + 5 * sp; mix_ = spin_ ? 1 : 0;
        g_ = target(GAIN); drv_ = k(DRIVE); swayD_ = k(SWAY) / 100; wid_ = k(WIDTH) / 100; vd_ = k(VDEP) / 100; turn_ = k(TURN) / 100; toneV_ = k(TONE); pick0_ = -1; lastTone_ = -1;
    }
    bool fast() const { return spin_ == 2 || (spin_ == 1 && lever_); }
    double target(int) const { return std::pow(10.0, k(GAIN) / 20); }
    double rnd() { noise_ = noise_ * 1664525u + 1013904223u; return (int32_t)noise_ / 2147483648.0; }
    double touch(double vel) const { const double s = k(VSENS) / 100; return 1 - s + s * vel * vel * 1.25; }

    // ---- the struck ones ----
    void strike(V& v) {
        const double f = hz(v.pitch), top = .45 * sr_, vs = k(VSENS) / 100, hard = 1 - vs + vs * std::min(1.0, v.vel);
        v.amp = touch(v.vel);
        if (v.kind == EPIANO) {
            const double ratio[4] = {1, reed_ ? 2.01 : 6.27, reed_ ? 3.02 : 17.55, 1.0015}, bell = k(BELL) / 100;
            const double lv[4] = {1, bell * (reed_ ? .22 : .30) * hard, bell * (reed_ ? .10 : .10) * hard * hard, .12};
            const double sec = .35 + 9 * std::pow(k(RINGS) / 100, 2), low = std::exp2((60 - v.pitch) / 22.0);
            const double t60[4] = {sec * low, reed_ ? sec * .5 * low : .9 * low * (.4 + k(RINGS) / 100), reed_ ? sec * .3 * low : .18 * low, sec * low * 1.4};
            v.tones = 4;
            for (int i = 0; i < 4; i++) { v.w[i] = f * ratio[i]; v.fade[i] = t60[i]; v.im[i] = 0; v.re[i] = v.w[i] < top ? lv[i] : 0; }
            v.thump = .05 * hard;
        } else if (v.kind == CLAV) {
            const double B = 1.2e-4 * std::exp2((v.pitch - 48) / 12.0), bite = k(BITE) / 100, mute = k(MUTE) / 100;
            const double sec = (.25 + 5 * std::pow(k(RINGS) / 100, 1.5)) * std::exp2((60 - v.pitch) / 24.0) * std::pow(.035, mute);
            v.tones = 0;
            for (int n = 1; n <= kTones; n++) {
                const double fn = f * n * std::sqrt(1 + B * n * n); if (fn > top) break;
                const double hit = std::sin(n * TAU / 2 * .11) / std::pow(n, 1.35 - .75 * bite) * std::exp(-n * (1 - hard) * .16) * std::exp(-n * mute * .07);
                const double nk = std::sin(n * TAU / 2 * .23), br = std::sin(n * TAU / 2 * .07) * 1.7;
                const double q = pick_ == 0 ? nk : pick_ == 1 ? br : pick_ == 2 ? .62 * (nk + br) : 1.1 * (nk - br);
                const int i = v.tones++; v.w[i] = fn; v.re[i] = 1.7 * hit * q; v.im[i] = 0; v.fade[i] = sec / (1 + .06 * std::pow(n, 1.4));
            }
            v.thump = .08 * hard;
        } else {
            for (int i = 0; i < 3; i++) v.ph[i] = hash(v.pitch, i + (int)(v.num % 7) * 3);
            v.wow = hash(v.pitch, 40);
        }
        v.pmWas = 0; aim(v);
    }
    void letGo(V& v) {
        if (v.kind == EPIANO || v.kind == CLAV) { v.pmWas = 0; if (v.kind == CLAV) v.thump = .05; aim(v); }
    }
    // turns the tones at the pitch the wheel says; a key that is up damps them
    void aim(V& v) {
        if (v.pmWas == pm_ && ct_) return;
        v.pmWas = pm_;
        const double up = v.held ? 0 : 6.9 / (std::max(.01, k(REL)) * (v.kind == CLAV ? .4 : 1) * sr_);
        for (int i = 0; i < v.tones; i++) {
            const double a = TAU * std::min(v.w[i] * pm_, .49 * sr_) / sr_, m = std::exp(-6.9 / (v.fade[i] * sr_) - up);
            v.cr[i] = m * std::cos(a); v.ci[i] = m * std::sin(a);
        }
    }
    void voice(V& v, double& l, double& r) {
        v.age++;
        if (v.kind == TAPE) return strip(v, l, r);
        double y = 0;
        double* re = v.re; double* im = v.im;
        for (int i = 0; i < v.tones; i++) { const double a = re[i] * v.cr[i] - im[i] * v.ci[i]; im[i] = re[i] * v.ci[i] + im[i] * v.cr[i]; re[i] = a; }
        if (v.kind == EPIANO) {
            const double x = im[0] + im[1] + im[2] + im[3], m = v.amp * bark_ * v.env;   // env: less for high keys (control())
            if (reed_) y = x / (1 - .8 * std::max(-1.0, std::min(1.1, m * x * .55)));
            else { const double u = .45 + m * x; y = (1 / (1 + 1.6 * u * u) - .7553) / -.8214 / std::max(.05, m); }
            y *= .42 * v.amp;
        } else { for (int i = 0; i < v.tones; i++) y += im[i]; y *= .40 * v.amp; }
        if (v.thump > 1e-5) { y += v.thump * rnd() * v.amp; v.thump *= thC_; }
        const double pan = (v.pitch - 60) / 48.0 * .5 * wid_;
        v.lastL = y * (1 - pan); v.lastR = y * (1 + pan); l += v.lastL; r += v.lastR;
    }
    void strip(V& v, double& l, double& r) {
        const bool on = v.held && !v.over;
        v.env += on ? (1.02 - v.env) * attC_ : -v.env * relC_; if (v.env > 1) v.env = 1;
        double a = 0, b = 0;
        if (reel_ == 2) {
            v.ph[0] += v.dt[1]; v.ph[0] -= std::floor(v.ph[0]);
            const double q = TAU * v.ph[0], s = std::sin(q), c = std::cos(q);
            a = b = .44 * (s + .28 * 2 * s * c + .10 * s * (3 - 4 * s * s)) + .035 * rnd() * (1 + 2 * std::exp(-v.age / (.05 * sr_)));
        } else {
            double s[3];
            for (int i = 0; i < 3; i++) { v.ph[i] += v.dt[i]; if (v.ph[i] >= 1) v.ph[i] -= 1; s[i] = saw(v.ph[i], v.dt[i]); }
            a = .30 * (s[0] + s[1] * (1 + .8 * wid_) + s[2] * (1 - .8 * wid_)); b = .30 * (s[0] + s[1] * (1 - .8 * wid_) + s[2] * (1 + .8 * wid_));
        }
        const double g = v.env * v.amp * .34; v.lastL = 0; v.lastR = 0;
        tL_ += a * g; tR_ += b * g; taped_ = true; (void)l; (void)r;
        if (!on && v.env < 1e-5) v.on = false;
    }

    // ---- the wheels ----
    double wheels() {
        double y = 0;
        for (int j = 0; j < nWheel_; j++) {
            const int i = list_[j];
            const double a = wre_[i] * wcr_[i] - wim_[i] * wci_[i]; wim_[i] = wre_[i] * wci_[i] + wim_[i] * wcr_[i]; wre_[i] = a;
            wa_[i] += (wt_[i] - wa_[i]) * wc_; y += wim_[i] * wa_[i];
        }
        scan_.put(y);
        if (vd_ > 1e-4 || k(VDEP) > 0) {
            scanPh_ += 6.9 / sr_; if (scanPh_ >= 1) scanPh_ -= 1;
            const double w = scan_.at(sr_ * (.0007 + .0006 * vd_ * std::sin(TAU * scanPh_)));
            const double m = std::min(1.0, vd_ * 8);
            y += ((chorus_ ? .62 * (y + w) : w) - y) * m;
        }
        return y * .115;
    }
    // which wheels a key sounds: in a tuning of the song a drawbar takes the wheel nearest to its own pitch, so an octave stays one
    void wire(V& v) const {
        for (int i = 0; i < 9; i++) {
            v.wheel[i] = fold(v.pitch + kFoot[i] - kLow);
            if (!tuning().on) continue;
            double want = tuned(v.pitch) + kFoot[i], best = 1e9; const double top = tuned(kLow + kWheels - 1), low = tuned(kLow);
            if (top - low > 24) { while (want > top + .5) want -= 12; while (want < low - .5) want += 12; }
            for (int w = 0; w < kWheels; w++) { const double off = std::fabs(tuned(kLow + w) - want); if (off < best - 1e-9) { best = off; v.wheel[i] = w; } }
        }
    }
    void retuned() override { wTune_ = -1; for (V& v : v_) if (v.on && v.kind == ORGAN) wire(v); }
    static int fold(int i) { while (i < 0) i += 12; while (i >= kWheels) i -= 12; return i; }

    void control() {
        const double c = 1 - std::exp(-kCt / (.012 * sr_));
        g_ += (target(GAIN) - g_) * c; drv_ += (k(DRIVE) - drv_) * c; swayD_ += (k(SWAY) / 100 - swayD_) * c; wid_ += (k(WIDTH) / 100 - wid_) * c; vd_ += (k(VDEP) / 100 - vd_) * c;
        turn_ += (k(TURN) / 100 - turn_) * c; toneV_ += (k(TONE) - toneV_) * c; mix_ += ((spin_ ? 1 : 0) - mix_) * c;
        if (std::fabs(toneV_ - lastTone_) > 1e-3) { lastTone_ = toneV_; for (Svf& f : toneF_) f.set(350 * std::pow(57, toneV_ / 100), .72, sr_); }
        bark_ = .06 + 1.5 * std::pow(k(BARK) / 100, 1.3); thC_ = std::exp(-1 / (.004 * sr_));
        attC_ = 1 - std::exp(-3.2 / (k(ATT) * sr_)); relC_ = 1 - std::exp(-5 / (k(REL) * sr_));
        const double dr = kCt / sr_, to = fast() ? 1 : 0;   // the horn is light and quick, the drum heavy
        hs_ += (.8 + 5.9 * to - hs_) * (1 - std::exp(-dr / .5)); ds_ += (.7 + 5 * to - ds_) * (1 - std::exp(-dr / 1.6));
        split_[0].set(800, .7071, sr_); split_[1].set(800, .7071, sr_);
        const double age = k(AGE) / 100;
        if (pick0_ != reel_ + 10 * age) { pick0_ = reel_ + 10 * age; for (int ch = 0; ch < 2; ch++) { for (int i = 0; i < 4; i++) body_[ch][i].set(kReel[std::min(1, reel_)][i].f, kReel[std::min(1, reel_)][i].q, sr_); dark_[ch].set(11000 * std::pow(.28, age), .7, sr_); } }
        organ();
        for (V& v : v_) {
            if (!v.on || v.kind == ORGAN) continue;
            if (v.kind == TAPE) {
                const double t = (double)v.age / sr_, f = hz(v.pitch) * pm_ / sr_;
                const double wow = age * (.0045 * std::sin(TAU * (.63 * t + v.wow)) + .0016 * std::sin(TAU * (6.7 * t + 3 * v.wow))) - .03 * age * std::exp(-t / .03);
                const double vib = reel_ == 1 ? .0045 : .0032, in = 1 - std::exp(-t / .35);
                for (int i = 0; i < 3; i++) v.dt[i] = std::min(.45, f * (1 + wow + (i - 1) * (reel_ == 1 ? .0035 : .0045) + in * vib * std::sin(TAU * ((5.1 + .37 * i) * t + .31 * i + v.wow))));
                v.over = ends_ && t > 8;
                continue;
            }
            v.env = std::min(1.0, std::exp2((72 - v.pitch) / 18.0)); aim(v);
            double e = 0; for (int i = 0; i < v.tones; i++) e += v.re[i] * v.re[i] + v.im[i] * v.im[i];
            if (e < 1e-9 && v.thump <= 1e-5) v.on = false;
        }
        if (++say_ % 48 == 0) report();
    }
    void organ() {
        for (int j = 0; j < nWheel_; j++) wt_[list_[j]] = 0;
        bool any = false; for (const V& v : v_) any |= v.on && v.kind == ORGAN;
        const double click = k(CLICK) / 100;
        wc_ = 1 - std::exp(-1 / ((.0045 * std::pow(.03, click)) * sr_));
        if (any) {
            double bar[9]; for (int i = 0; i < 9; i++) bar[i] = k(i) < .05 ? 0 : std::pow(10.0, (k(i) - 8) * 3 / 20) * std::min(1.0, k(i));
            const double perc = k(PERC) / 100 * 1.6 * pe_; pe_ *= std::exp(-kCt / (.16 * sr_));
            const int pf = third_ ? 4 : 3;
            for (V& v : v_) {
                if (!v.on || v.kind != ORGAN) continue;
                v.age += kCt; if (!v.held) v.rel += kCt;
                bool left = false; const double a = 1 - k(VSENS) / 100 * .5 + k(VSENS) / 100 * .5 * v.vel;
                for (int i = 0; i < 9; i++) {
                    const double wait = click * .006 * hash(v.pitch, i) * sr_;                // the contacts close and open one by one
                    const bool shut = v.held ? v.age > wait : v.rel < wait; left |= shut;
                    if (shut && bar[i] > 0) wt_[v.wheel[i]] += bar[i] * a;
                }
                if (v.held && perc > 1e-4) wt_[v.wheel[pf]] += perc;
                if (!v.held && !left) v.on = false;
            }
        } else if (!nWheel_) return;
        nWheel_ = 0; const double tune = pm_ * std::exp2((k(TUNE) + k(FINE) / 100) / 12);
        const bool turned = tune != wTune_; wTune_ = tune;
        for (int i = 0; i < kWheels; i++) {
            if (turned) { const double w = TAU * std::min(.49 * sr_, 440 * std::exp2((tuned(kLow + i) - 69) / 12.0) * tune) / sr_; wcr_[i] = std::cos(w); wci_[i] = std::sin(w); }
            if (wt_[i] <= 0 && wa_[i] < 1e-6) { wa_[i] = 0; continue; }
            const double m = 1.5 - .5 * (wre_[i] * wre_[i] + wim_[i] * wim_[i]); wre_[i] *= m; wim_[i] *= m;   // keeps its size
            list_[nWheel_++] = i;
        }
    }

    // ---- what all of them go through ----
    void finish(double& l, double& r) {
        if (taped_) {
            taped_ = false; double x[2] = {tL_, tR_}; tL_ = tR_ = 0;
            for (int ch = 0; ch < 2; ch++) {
                double y = reel_ == 1 ? 0 : reel_ == 2 ? x[ch] : .3 * x[ch];
                if (reel_ < 2) for (int i = 0; i < 4; i++) { Svf& f = body_[ch][i]; f.tick(x[ch]); y += kReel[reel_][i].g * f.bp * f.k * (reel_ ? 2.6 : 1); }
                y += k(AGE) * 6e-6 * rnd(); dark_[ch].tick(y); (ch ? r : l) += dark_[ch].lp * 1.5;
            }
        }
        const double in = 1 + drv_ * drv_ * .0014, out = 1 / std::pow(in, .62);
        l = warm_[0].tick(l * in) * out; r = warm_[1].tick(r * in) * out;
        toneF_[0].tick(l); l = toneF_[0].lp; toneF_[1].tick(r); r = toneF_[1].lp;
        if (swayD_ > 1e-4) {
            swayPh_ += k(SRATE) / sr_; if (swayPh_ >= 1) swayPh_ -= 1;
            const double s = std::sin(TAU * swayPh_), dl = 1 - swayD_ * .5 * (1 + s), side = 1 - swayD_ * .5 * (1 + s * (1 - 2 * wid_));
            l *= dl; r *= side;
        }
        if (mix_ > 1e-4) speaker(l, r);
        l *= g_; r *= g_;
    }
    void speaker(double& l, double& r) {   // a horn over 800 Hz and a drum under it, two microphones a quarter turn apart
        const double x = .5 * (l + r);
        split_[0].tick(x); const double low = split_[0].lp, high = x - low;
        horn_[0].put(high); drum_[0].put(low);
        hp_ += hs_ / sr_; if (hp_ >= 1) hp_ -= 1; dp_ += ds_ / sr_; if (dp_ >= 1) dp_ -= 1;
        double o[2];
        for (int ch = 0; ch < 2; ch++) {
            const double a = std::cos(TAU * (hp_ + ch * .25)), b = std::cos(TAU * (ch * .25 - dp_));
            o[ch] = horn_[0].at(sr_ * (.0006 - .00045 * turn_ * a)) * (1 - turn_ * .38 * (1 - a)) * 1.15 + drum_[0].at(sr_ * (.0005 - .0002 * turn_ * b)) * (1 - turn_ * .22 * (1 - b)) * 1.08;
        }
        l += (o[0] - l) * mix_; r += (o[1] - r) * mix_;
    }
    void report() {
        float o[kSay] = {}; o[0] = (float)hp_; o[1] = (float)(mix_ > .5 ? hs_ : 0);
        int n = 2;
        for (const V& v : v_) if (v.on && n < kSay) {
            double e = v.kind == ORGAN ? (v.held ? .8 : 0) : v.kind == TAPE ? v.env * .8 : 0;
            if (v.kind == EPIANO || v.kind == CLAV) { for (int i = 0; i < v.tones; i++) e += v.re[i] * v.re[i] + v.im[i] * v.im[i]; e = std::sqrt(e) * v.amp; }
            o[n++] = (float)(v.pitch + std::min(.99, e));
        }
        std::memcpy(dr_, o, sizeof o); seq_++;
    }

    const double* d_[kN];
    int kind_ = ORGAN, pick_ = 2, reel_ = 0, spin_ = 0; bool third_ = false, chorus_ = false, reed_ = false, ends_ = false, lever_ = false;
    std::array<V, kVoices> v_;
    double wre_[kWheels] = {}, wim_[kWheels] = {}, wcr_[kWheels] = {}, wci_[kWheels] = {}, wa_[kWheels] = {}, wt_[kWheels] = {}, wc_ = 1, wTune_ = -1; int list_[kWheels] = {}, nWheel_ = 0;
    double pm_ = 1, pe_ = 0, cut_ = 0, cutC_ = 0, bark_ = 0, thC_ = 0, attC_ = 0, relC_ = 0, tL_ = 0, tR_ = 0;
    double g_ = 1, drv_ = 0, swayD_ = 0, swayPh_ = 0, wid_ = 0, vd_ = 0, turn_ = 0, toneV_ = 0, lastTone_ = -1, mix_ = 0, hs_ = .8, ds_ = .7, hp_ = 0, dp_ = 0, scanPh_ = 0, pick0_ = -1;
    bool awake_ = false, taped_ = false; long ct_ = 0, quiet_ = 0; uint32_t noise_ = 1, count_ = 0, seq_ = 0; int say_ = 0;
    Line scan_, horn_[1], drum_[1]; Svf split_[2], body_[2][4], dark_[2], toneF_[2]; Warm warm_[2];
    float dr_[kSay] = {};
};
}  // namespace

REGISTER_AL_INSTRUMENT("keybd", Keys);
}  // namespace inst
}  // namespace al
