// SPDX-License-Identifier: GPL-3.0-or-later
// Cicadas ('cicad', 31 Dec 2026, Ilja's ask): a chorus of up to 48 cicadas that sings along with the song: in its chords, on its
// beat, in the background. Nothing is sampled; every insect is a small physical model.
//
// How a cicada sounds, and how it is made here (Young and Bennet-Clark, J. Exp. Biol. 173, 1992, and 198, 1995):
//   - two ribbed plates (tymbals) buckle some 230 times a second. Every rib that gives way is a click, and the clicks of one
//     buckling follow each other one period of the song apart, so they add up (Ribs);
//   - the clicks ring the air in the hollow belly, a Helmholtz resonator of about 4.3 kHz with a Q of 5 to 15 (Whistle). The
//     large Quesada gigas whistles at 1.29 kHz, its pulses melt into one tone (arXiv q-bio/0608011).
//   The belly is two complex poles in a row (a pulse that swells before it dies away, as the measured ones do). Their answer to
//   a click between two samples is written down exactly, so the pitch is exact and what folds back lies some 24 dB an octave down.
//   - a chorus calls together: each hears the others and falls in step (PMC7246199). Together says how far.
//
// In tune: the belly rings on a note of the song and the buckling runs a whole number of octaves (or octaves and a fifth, where
// that note is allowed) below it, so all of the buzz belongs to the chord. At 0 every insect keeps its own pitch, as in nature.
// Time: everything comes from the song's beat and the seed, so an export is what was heard, also from the middle of the song.
// It is rendered in pieces of 32 samples counted from its own first one: the same for every block size.
#include <array>
#include <cstring>
#include "../dsp/al_dsp.h"
#include "../engine/core/cicada_place.h"
#include "../engine/core/song_notes.h"
#include "space.h"
#include "inst_dsp.h"
#include "instrument.h"

namespace al {
namespace inst {
namespace {

constexpr int CT = 32, NB = cicada::kMost, LANE = 8;
enum K { MANY, TOG, CALL, CYC, CHOP, NOTEL, PUMP, INT, REG, OCT, DET, GLIDE, PR, RIBS, RES, ROUGH, VARY, HAZE, CUT, ATT, REL, WIDTH, DEPTH, SPACE, SEED, TUNE, FINE, VSENS, GAIN, kN };
enum Song { Hum, Pharaoh, Ticks, Evening, Siren, Rattle };
enum Turn { All, Sides, Notes, OneByOne, Wave };
enum Pat { Even, Off, Gallop, Three, Track };

struct Glide { double v = 0, t = 0; void go(double c) { v = t + (v - t) * c; if (std::fabs(v - t) < 1e-9) v = t; } };
inline double smooth(double u) { u = dsp::clamp(u, 0, 1); return u * u * (3 - 2 * u); }

struct Singer {
    cicada::Seat s{}; uint32_t rnd = 1;
    double pulse = 0, rib = 0, ribA = 0, note = 0, amp = 0; int ribs = 0; bool placed = false;
    double chance() { rnd = rnd * 1664525u + 1013904223u; return (double)rnd / 2147483648.0 - 1; }
};

class Cicadas : public Instrument {
public:
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = {
            {"many", "Singers", "", 1, 48, 20}, {"tog", "Together", "%", 0, 100, 85}, {"call", "Call length", "%", 5, 100, 80}, {"cyc", "Call time", "s", .1, 20, 4},
            {"chop", "Rhythm", "%", 0, 100, 0}, {"notel", "Note length", "%", 5, 100, 50}, {"pump", "Breathe", "%", 0, 100, 0},
            {"int", "In tune", "%", 0, 100, 100}, {"reg", "Register", "st", -36, 12, 0}, {"oct", "Octaves", "", 0, 3, 0}, {"det", "Detune", "ct", 0, 100, 8}, {"glide", "Glide", "s", 0, 4, .12},
            {"pr", "Pulse rate", "Hz", 20, 600, 230}, {"ribs", "Ribs", "", 1, 8, 3}, {"res", "Whistle", "%", 0, 100, 35}, {"rough", "Roughness", "%", 0, 100, 12}, {"vary", "Variety", "%", 0, 100, 30},
            {"haze", "Forest", "%", 0, 100, 15}, {"cut", "Bright", "Hz", 500, 20000, 14000}, {"att", "Attack", "s", .001, 20, .6}, {"rel", "Release", "s", .01, 20, 1.2},
            {"width", "Width", "%", 0, 100, 90}, {"depth", "Distance", "%", 0, 100, 40}, {"space", "Space", "%", 0, 100, 25}, {"seed", "Swarm", "", 1, 99, 1},
            {"tune", "Tune", "st", -24, 24, 0}, {"fine", "Fine", "ct", -100, 100, 0}, {"vsens", "Velocity", "%", 0, 100, 50}, {"gain", "Volume", "dB", -24, 12, 0}};
        return P;
    }
    Cicadas() { for (const ParamInfo& q : params()) vals_[q.key] = q.def; }   // every number exists: a live change never allocates
    void setText(const std::string& key, const std::string& v) override {
        const auto pick = [&](std::initializer_list<const char*> l) { int i = 0; for (const char* c : l) { if (v == c) return i; i++; } return 0; };
        if (key == "song") song_ = pick({"hum", "pharaoh", "ticks", "evening", "siren", "rattle"});
        else if (key == "turn") turn_ = pick({"all", "sides", "notes", "one", "wave"});
        else if (key == "pat") pat_ = pick({"even", "off", "gallop", "three", "track"});
        else if (key == "rate") { static const struct { const char* k; double b; } B[] = {{"1/4", 1}, {"1/2", 2}, {"1", 4}, {"2", 8}, {"4", 16}, {"8", 32}}; rate_ = 0; for (auto& q : B) if (v == q.k) rate_ = q.b; }
        else if (key == "div") { static const struct { const char* k; double b; } B[] = {{"1/4", 1}, {"1/8", .5}, {"1/8T", 1 / 3.}, {"1/16", .25}, {"1/16T", 1 / 6.}, {"1/32", .125}}; div_ = .25; for (auto& q : B) if (v == q.k) div_ = q.b; }
        else if (key == "from") fromKey_ = v == "key";
        else if (key == "plays") auto_ = v == "song";
        else if (key == "src") { ownKeys_ = v.empty() || v == "off"; bassOnly_ = v == "bass"; }
    }
    bool liveText(const std::string& key, const std::string&) const override { return key == "song" || key == "turn" || key == "pat" || key == "rate" || key == "div" || key == "from" || key == "plays"; }
    void setJson(const JValue& o) override { Params q; q.v = o; notes_.read(q); Instrument::setJson(o); }
    void songBeat(double beat, double bpf, bool rolling) override {
        base_ = rolling ? beat : base_ + (double)at_ * bpf_; at_ = 0; bpf_ = bpf;    // standing: its own clock goes on
        rolling_ = rolling;
    }
    void follow(const Instrument& main) override {
        const Cicadas& m = static_cast<const Cicadas&>(main);
        song_ = m.song_; turn_ = m.turn_; pat_ = m.pat_; rate_ = m.rate_; div_ = m.div_; fromKey_ = m.fromKey_; ownKeys_ = m.ownKeys_; bassOnly_ = m.bassOnly_;   // a lane sings only its own notes
    }
    bool restsExact() const override { return !auto_; }
    int drRead(float* o, uint32_t& seq) const override { if (!seq_) return 0; seq = seq_; std::memcpy(o, dr_, sizeof dr_); return 50; }

protected:
    void reset() override {
        on_ = false; nk_ = 0; pos_ = CT; room_.prepare(sr_); pitchModReset(); settle(); seq_ = 0; pmSt_ = 0; say_ = 0; base_ = 0; at_ = 0; rolling_ = false;
        gain_ = gainT(); space_ = p("space") / 100; kc_ = 1 - std::exp(-1 / (.01 * sr_));
    }
    void settle() override { const auto& P = params(); for (int i = 0; i < kN; i++) g_[i].v = g_[i].t = p(P[i].key); gain_ = gainT(); space_ = p("space") / 100; }
    void changed(const std::string& key) override { const auto& P = params(); for (int i = 0; i < kN; i++) if (P[i].key == key) { g_[i].t = p(key); return; } }
    void onNoteOn(int pitch, double vel) override {
        velT_ = nk_ ? std::max(velT_, vel) : vel;
        const bool first = !nk_; for (int i = 0; i < nk_; i++) if (keys_[i] == pitch) return;
        if (nk_ < 16) keys_[nk_++] = pitch;
        if (first) { if (!rolling_ && !on_) { base_ = 0; at_ = 0; } keyBeat_ = now(); }
        if (!on_) begin();
    }
    void onNoteOff(int pitch) override { for (int i = 0; i < nk_; i++) if (keys_[i] == pitch) { if (nk_ == 1) last_ = pitch; for (int j = i + 1; j < nk_; j++) keys_[j - 1] = keys_[j]; nk_--; return; } }
    void onAllOff() override { nk_ = 0; hush_ = true; }

    void renderSpan(float* L, float* R, int n) override {
        double send[CT], ret[CT];
        for (int i = 0; i < n;) {
            if (!on_ && auto_ && rolling_) { begin(); hush_ = false; }
            if (!on_ && pos_ >= CT && !room_.ringing()) { for (int k = i; k < n; k++) { L[k] = R[k] = 0; pitchMod(sr_); } at_ += n - i; pmSt_ = 0; for (Glide& g : g_) g.v = g.t; gain_ = gainT(); space_ = g_[SPACE].t / 100; return; }
            if (pos_ >= CT) tick();
            const int m = std::min(n - i, CT - pos_);
            const double gt = gainT();
            for (int k = 0; k < m; k++) {
                L[i + k] = oL_[pos_ + k]; R[i + k] = oR_[pos_ + k]; send[k] = oS_[pos_ + k];
                space_ += (g_[SPACE].t / 100 - space_) * kc_; ret[k] = space_ < 1e-5 ? 0 : space_ * 2;
            }
            double pm = 1; for (int k = 0; k < m; k++) pm = pitchMod(sr_);
            pmSt_ = pm == 1 ? 0 : 12 * std::log2(pm);
            room_.process(send, ret, L + i, R + i, m);
            for (int k = 0; k < m; k++) { gain_ += (gt - gain_) * kc_; L[i + k] *= (float)gain_; R[i + k] *= (float)gain_; }
            pos_ += m; at_ += m; i += m; tell(m);
        }
    }

private:
    double gainT() const { return std::pow(10.0, p("gain") / 20); }
    double now() const { return base_ + (double)at_ * bpf_; }
    void begin() {
        on_ = true; pos_ = CT; hush_ = false; lev_ = 0; t_ = 0; vel_ = velT_; lpL_.reset(); lpR_.reset(); farL_.reset(); farR_.reset(); hz_[0].reset(); hz_[1].reset(); hazeG_ = 0; nz_.seed(4242); pumpG_ = 1;
        std::memset(r1_, 0, sizeof r1_); std::memset(i1_, 0, sizeof i1_); std::memset(r2_, 0, sizeof r2_); std::memset(i2_, 0, sizeof i2_);
        std::memset(gl_, 0, sizeof gl_); std::memset(gr_, 0, sizeof gr_); std::memset(fl_, 0, sizeof fl_); std::memset(fr_, 0, sizeof fr_);
        seedNow_ = (int)std::lround(g_[SEED].t);
        for (int i = 0; i < NB; i++) { Singer& q = z_[i]; q = Singer(); q.s = cicada::seat(i, seedNow_); q.rnd = (uint32_t)(seedNow_ * 977 + i * 6151 + 1); q.pulse = -1; }
    }
    // the pitch classes to sing now, 12 bits; 0: the held keys themselves
    int songBits(double beat) const {
        if (ownKeys_) return 0;
        if (bassOnly_) { for (int i = notes_.stepAt(beat); i >= 0; i--) if (notes_.low[i]) return 1 << (notes_.low[i] - 1); }
        for (int s = notes_.stepAt(beat); s >= 0; s--) if (notes_.ch[s]) return notes_.ch[s];   // where no chord sounds the last one goes on
        int m = notes_.at(beat); if (m == 0xFFF) return 0;
        int c = 0; for (int i = 0; i < 12; i++) c += m >> i & 1;
        return c > 5 ? SongNotes::five((uint16_t)m, notes_.root) : m;      // a whole key at once is a cluster: its five notes that go together
    }
    // seconds since the last note of the rhythm began and how long that one is; less than 0: none yet
    void step(double b, double spb, double& age, double& len) const {
        const double d = div_;
        if (pat_ == Track && notes_.n) {
            const int s = notes_.stepAt(b); if (s < 0 || !notes_.m[s]) { age = -1; len = 0; if (s > 0 && notes_.m[s - 1]) { age = (b - notes_.b[s - 1]) * spb; len = (notes_.b[s] - notes_.b[s - 1]) * spb; } return; }
            age = (b - notes_.b[s]) * spb; len = std::min(4.0, notes_.next(b) - notes_.b[s]) * spb; return;
        }
        double on = std::floor(b / d) * d; len = d;
        if (pat_ == Off) on = std::floor(b / d - .5) * d + .5 * d;
        else if (pat_ == Gallop) { const double k = std::floor(b / d), q = std::fmod(std::fmod(k, 4) + 4, 4); if (q == 0) on -= d; }          // rest on the kick, then three
        else if (pat_ == Three) { const double k = std::floor(b / d), q = std::fmod(std::fmod(k, 8) + 8, 8); const int o = q >= 6 ? 6 : q >= 3 ? 3 : 0; on = (k - q + o) * d; len = (o == 6 ? 2 : 3) * d; }
        age = (b - on) * spb; len *= spb;
    }
    static double gate(double age, double len, double part, double soft) {     // one note: up in 4 ms, held for its part, let go
        if (age < 0) return 0;
        const double hold = std::max(.012, len * part), up = std::min(1.0, age / soft);
        return age < hold ? up : up * std::exp(-(age - hold) / (.35 * soft + .008));
    }

    void tick() {
        pos_ = 0; const double c12 = std::exp(-CT / (.012 * sr_)); for (Glide& g : g_) g.go(c12);
        const double dt = CT / sr_, spb = 60 / std::max(1.0, bpm_), B = now(); double v[kN]; for (int i = 0; i < kN; i++) v[i] = g_[i].v;
        const bool gateOn = !hush_ && (nk_ > 0 || (auto_ && rolling_));
        t_ += dt; if (gateOn) lev_ += (1 - lev_) * (1 - std::exp(-dt / .004)); else lev_ *= std::exp(-(hush_ ? 1 / .004 : 6.9 / std::max(.01, v[REL])) * dt);
        vel_ += (velT_ - vel_) * (1 - std::exp(-dt / .02));
        const int seed = (int)std::lround(g_[SEED].t); if (seed != seedNow_) { seedNow_ = seed; for (int i = 0; i < NB; i++) z_[i].s = cicada::seat(i, seed); }
        const int n = (int)dsp::clamp(std::lround(g_[MANY].t), 1, NB), nv = (std::max(n, was_) + LANE - 1) / LANE * LANE; was_ = n;

        // ---- what they sing
        static constexpr double kHome[6] = {108.1, 87.7, 110, 105, 87.6, 112};    // the notes of 4.3, 1.3, 4.7, 3.5, 1.29 and 5.3 kHz
        const int low = nk_ ? *std::min_element(keys_, keys_ + nk_) : last_; if (nk_) last_ = low;
        const double home = kHome[song_] + v[REG]; const int bits = songBits(B); const bool byKey = !bits && nk_ > 0;
        if (byKey) { held_ = nk_; std::memcpy(hk_, keys_, sizeof(int) * (size_t)nk_); std::sort(hk_, hk_ + held_); }
        int pcs[12], np = 0; if (bits) for (int i = 0; i < 12; i++) if (bits >> i & 1) pcs[np++] = i;
        const int nn = bits ? np : std::max(1, held_), oct = (int)std::lround(g_[OCT].t), keyUp = 12 * (int)std::lround((home - 60) / 12);
        const double mid = home + (nk_ || !auto_ ? low - 60 : 0), tun = v[INT] / 100;

        // ---- when: the call every singer is in, and the notes of the rhythm
        const double cyc = rate_ > 0 ? rate_ : std::max(.1, v[CYC]) / spb, T = v[TOG] / 100, apart = (1 - T) * (1 - T * .3), B0 = fromKey_ && nk_ + held_ > 0 ? keyBeat_ : 0, part = v[CALL] / 100;
        const double chop = v[CHOP] / 100, notel = v[NOTEL] / 100, vary = v[VARY] / 100, pump = v[PUMP] / 100;
        { const double f = B - std::floor(B), want = 1 - pump * (1 - smooth(f / .75)); pumpG_ += (want - pumpG_) * (1 - std::exp(-dt / .004)); }
        const double vs = v[VSENS] / 100, level = lev_ * (1 - vs * .85 * (1 - vel_)) * pumpG_;
        const double Q = 4 * std::pow(20.0, v[RES] / 100), rough = v[ROUGH] / 100, gl = v[GLIDE] < .002 ? 1 : 1 - std::exp(-dt * 4.6 / v[GLIDE]);
        const double share = .36 / std::sqrt((double)n); double sum = 0;
        int nev = 0; int16_t after = -1; std::fill(head_, head_ + CT, (int16_t)-1);
        for (int i = 0; i < nv; i++) {
            Singer& q = z_[i]; const cicada::Seat& s = q.s; const int who = i % nn;
            double shift = 0;                                                       // whose turn it is
            if (turn_ == Sides) shift = s.x > 0 ? .5 : 0; else if (turn_ == Notes) shift = (double)who / nn; else if (turn_ == OneByOne) shift = (double)i / n; else if (turn_ == Wave) shift = .5 * (s.x + 1) * .75;
            const double c = (B - B0) / cyc - shift - apart * s.ph, ci = std::floor(c), len = turn_ == All || turn_ == Wave ? part : turn_ == Sides ? part * .5 : part / (turn_ == Notes ? nn : std::min(n, 4));
            const double late = apart * std::max(0.0, 1 - len) * cicada::hash01((uint32_t)(int64_t)ci * 2654435761u + (uint32_t)i * 40503u);
            double x = (c - ci - late) / len, a = 0, bend = 0, chopped = chop; const bool whole = len > .995;
            if (x < 1) {
                const double sec = len * cyc * spb, in = std::min(.25, .03 / sec), up = whole ? 1 : smooth(x / std::max(in, .12)), dn = whole ? 1 : smooth((1 - x) / std::max(in, .15));
                switch (song_) {
                    case Pharaoh: a = up * smooth((1 - x) / .22); bend = -5.5 * smooth((x - .7) / .3); break;
                    case Ticks: if (x < .55) { a = .8 * smooth(x / in); chopped = 1; } else { const double u = (x - .55) / .45; a = smooth(u / .3) * smooth((1 - u) / .3) * 1.2; bend = 2 * std::sin(3.14159 * std::min(1.0, u * 1.3)) - 4 * smooth((u - .7) / .3); } break;
                    case Evening: a = smooth(x / in) * smooth((1 - x) / in) * (1 - .72 * x); bend = -2.6 * x * std::sqrt(x); chopped = std::max(chop, .92); break;
                    case Siren: a = smooth(x / .06) * dn * (.45 + .55 * smooth(x / .5)); bend = -7 * (1 - smooth(x / .45)) - 2.5 * smooth((x - .88) / .12); if (x < .32) chopped = std::max(chop, 1 - smooth((x - .22) / .1)); break;
                    case Rattle: a = up * dn * (.6 + .4 * std::sin(6.28318 * (18 + 4 * s.own) * (B * spb) + 6 * s.ph)); break;
                    default: a = up * dn;
                }
                // Siren and Pharaoh rest on the note and only slide to it or away; the other two would slide off the chord for half their call: in tune they lean instead
                if (song_ == Ticks || song_ == Evening) bend *= 1 - .85 * tun;
                bend *= 1 + .3 * vary * s.own2;
            }
            if (chopped > .001 && a > 0) {
                double age, l; const double scat = (.05 * apart + .004 * vary) * (s.own2 + 1); step(B - scat / spb, spb, age, l);
                a *= 1 - chopped * (1 - gate(age, l, notel, .004));
                if (song_ == Evening && age >= 0) bend += .8 * std::exp(-age / .02) - .7 * (1 - .85 * tun) * std::min(1.0, age / .12);       // every "ka" starts high and falls
            }
            const double join = v[ATT] <= .004 ? 1 : smooth(t_ / std::max(.004, v[ATT] * (.45 + .55 * s.ph)));
            const double life = 1 + vary * .35 * std::sin(B * spb * (1.1 + s.own) + 9 * s.ph);
            a = i < n ? a * join * life * level : 0;
            q.amp += (a - q.amp) * (1 - std::exp(-dt / .0025));

            // ---- its pitch
            const double nat = mid + vary * 2.2 * s.own; double aim = nat;
            if (bits) { const double at = mid - 12 * (oct ? (i / nn) % (oct + 1) : 0); const double pc = tuning().on ? tuned(60 + pcs[who]) : (double)pcs[who]; aim = pc + 12 * std::round((at - pc) / 12); }
            else if (held_ > 0) aim = tuned(hk_[who]) + keyUp - 12 * (oct ? (i / nn) % (oct + 1) : 0);
            aim = nat + (aim - nat) * tun;
            if (!q.placed) { q.note = aim; q.placed = true; } else q.note += (aim - q.note) * gl;
            const double m = q.note + bend + v[TUNE] + v[FINE] / 100 + pmSt_ + v[DET] / 100 * s.own2 + vary * .12 * std::sin(B * spb * (3.1 + 1.3 * s.own2) + s.ph * 20);
            const double fc = std::min(15000.0, std::min(.42 * sr_, dsp::mtof(m)));
            // the buckling: its own rate, or the nearest that makes the whole buzz belong to the note
            double pr = v[PR] * std::pow(2.0, vary * .35 * s.own2);
            { const double r = std::max(1.0, fc / pr); double N = std::exp2(std::max(0.0, std::round(std::log2(r)))); const int root = ((int)std::lround(q.note) + 120 - 19) % 12;
              if (bits && (bits >> root & 1)) { const double N3 = 3 * std::exp2(std::max(0.0, std::round(std::log2(r / 3)))); if (std::fabs(std::log(r / N3)) < std::fabs(std::log(r / N))) N = N3; }
              pr = pr * std::pow(fc / N / pr, tun); }
            const double tau = Q / (3.14159265 * fc), k = std::exp(-1 / (tau * sr_)), w = 6.283185307 * fc / sr_;
            rr_[i] = (float)(k * std::cos(w)); ri_[i] = (float)(k * std::sin(w)); cn_[i] = (float)(2.718281828 / (tau * sr_));
            const int ribs = (int)std::max(1.0, std::min((double)std::lround(g_[RIBS].t), .7 * fc / pr));
            // as loud whatever the pulses do: rare ones add up in energy, dense ones in a tone
            const double e = 2.718281828 * tau, rare = pr * 2.718281828 * e / 8, dense = pr * e, one = ribs / std::sqrt(1 + ribs / (3 * Q)), amp = q.amp * share / (one * std::sqrt(rare + .5 * dense * dense * tun));
            const double per = sr_ / pr, rp = sr_ / fc;
            if (q.pulse < 0) q.pulse = q.s.ph * per;
            if (q.amp > 1e-5) {
                for (;;) {
                    double at; double A;
                    if (q.ribs > 0 && q.rib <= q.pulse) { if (q.rib >= CT) break; at = q.rib; A = q.ribA * amp; q.ribs--; q.rib += rp * (1 + .06 * rough * q.chance()); q.ribA *= .9; }
                    else { if (q.pulse >= CT) break; at = q.pulse; const double hit = 1 + .5 * rough * q.chance(); A = hit * amp; q.ribs = ribs - 1; q.rib = at + rp; q.ribA = hit * .9; q.pulse += per * std::max(.3, 1 + .22 * rough * rough * q.chance()); }
                    if (nev >= (int)ev_.size()) continue;
                    at = std::max(at, 0.0);
                    // it begins to ring at the next whole sample; after the last one of this piece: as if it had rung since, unheard, one sample before
                    const int on = std::min(CT - 1, (int)std::ceil(at)); const double d = on - at, kd = A * std::exp(-d / (tau * sr_)); Ev& E = ev_[(size_t)nev];
                    int16_t& to = d < 0 ? after : head_[on];
                    E.who = (int16_t)i; E.a = (float)(kd * std::cos(w * d)); E.b = (float)(kd * std::sin(w * d)); E.c = (float)(cn_[i] * d) * E.a; E.d = (float)(cn_[i] * d) * E.b; E.next = to; to = (int16_t)nev++;
                }
                q.pulse -= CT; q.rib -= CT;
            } else { q.pulse = q.s.ph * per; q.ribs = 0; }
            sum += q.amp * q.amp;

            // ---- its place in the trees
            const double z = s.z * v[DEPTH] / 100, side = turn_ == Sides ? cicada::apart(s.x) : s.x, pan = .785398 * (1 + side * v[WIDTH] / 100), g = 1 / (1 + 1.6 * z), nearG = g * (1 - z), farG = g * z * 1.25;
            const float gt[4] = {(float)(nearG * std::cos(pan) * 1.414), (float)(nearG * std::sin(pan) * 1.414), (float)(farG * std::cos(pan) * 1.414), (float)(farG * std::sin(pan) * 1.414)};
            const float slow = t_ <= dt * 1.5 ? 1.f : .06f; gl_[i] += (gt[0] - gl_[i]) * slow; gr_[i] += (gt[1] - gr_[i]) * slow; fl_[i] += (gt[2] - fl_[i]) * slow; fr_[i] += (gt[3] - fr_[i]) * slow;
        }
        // ---- the bellies ring
        float nl[CT] = {}, nr[CT] = {}, dl[CT] = {}, dr[CT] = {};
        for (int k = 0; k < CT; k++) {
            float A[LANE] = {}, Bq[LANE] = {}, C[LANE] = {}, D[LANE] = {};
            for (int b = 0; b < nv; b += LANE) {
                float* __restrict r1 = r1_ + b; float* __restrict i1 = i1_ + b; float* __restrict r2 = r2_ + b; float* __restrict i2 = i2_ + b; const float *rr = rr_ + b, *ri = ri_ + b, *cn = cn_ + b;
                for (int l = 0; l < LANE; l++) {
                    const float x = r2[l] + cn[l] * r1[l], y = i2[l] + cn[l] * i1[l], u = r1[l], w = i1[l];
                    r2[l] = rr[l] * x - ri[l] * y; i2[l] = rr[l] * y + ri[l] * x; r1[l] = rr[l] * u - ri[l] * w; i1[l] = rr[l] * w + ri[l] * u;
                }
            }
            for (int e = head_[k]; e >= 0; e = ev_[(size_t)e].next) { const Ev& E = ev_[(size_t)e]; const int i = E.who; r1_[i] += E.a; i1_[i] += E.b; r2_[i] += E.c; i2_[i] += E.d; }
            for (int b = 0; b < nv; b += LANE) for (int l = 0; l < LANE; l++) { const float y = i2_[b + l]; A[l] += y * gl_[b + l]; Bq[l] += y * gr_[b + l]; C[l] += y * fl_[b + l]; D[l] += y * fr_[b + l]; }
            for (int l = 0; l < LANE; l++) { nl[k] += A[l]; nr[k] += Bq[l]; dl[k] += C[l]; dr[k] += D[l]; }
        }
        for (int e = after; e >= 0; e = ev_[(size_t)e].next) { const Ev& E = ev_[(size_t)e]; const int i = E.who; r1_[i] += E.a; i1_[i] += E.b; r2_[i] += E.c; i2_[i] += E.d; }
        double tail = 0;
        for (int i = 0; i < nv; i++) { if (std::fabs(r1_[i]) + std::fabs(i1_[i]) + std::fabs(r2_[i]) + std::fabs(i2_[i]) < 1e-15f) r1_[i] = i1_[i] = r2_[i] = i2_[i] = 0; tail = std::max(tail, (double)std::fabs(r2_[i]) + std::fabs(i2_[i])); }
        // ---- the forest: the hundreds behind them, as one band of noise that swells with the chorus
        const double loud = std::sqrt(sum / n), hg = v[HAZE] / 100 * loud * .36 * std::sqrt(sr_ / 48000), dg = (hg - hazeG_) / CT;
        const double fz = dsp::clamp(dsp::mtof(home + v[TUNE] + (nk_ || !auto_ ? low - 60 : 0) + 1), 200, 12000);
        lpL_.set(v[CUT], .7, sr_); lpR_.set(v[CUT], .7, sr_); farL_.set(6500 - 3000 * v[DEPTH] / 100, .6, sr_); farR_.set(6500 - 3000 * v[DEPTH] / 100, .6, sr_);
        const bool hz = hg > 1e-7 || hazeG_ > 1e-7; if (hz) for (auto& f : hz_) f.set(fz, 2.2, sr_);
        const double open = smooth((v[CUT] - 14000) / 5000);     // all the way up: no filter
        for (int k = 0; k < CT; k++) {
            farL_.tick(dl[k]); farR_.tick(dr[k]); double l = nl[k] + farL_.lp, r = nr[k] + farR_.lp, w = .45 * (nl[k] + nr[k]) + 1.1 * (farL_.lp + farR_.lp);
            if (hz) { hazeG_ += dg; hz_[0].tick(nz_.next()); hz_[1].tick(nz_.next()); const double a = hz_[0].bandNorm() * hazeG_, b = hz_[1].bandNorm() * hazeG_; l += a; r += b; w += .6 * (a + b); }
            lpL_.tick(l); lpR_.tick(r); l = lpL_.lp + (l - lpL_.lp) * open; r = lpR_.lp + (r - lpR_.lp) * open;
            oL_[k] = (float)l; oR_[k] = (float)r; oS_[k] = (float)(w * .5);
        }
        loud_ = loud;
        if (!gateOn && lev_ < 2e-5 && tail < 1e-7) { on_ = false; held_ = 0; }
    }
    // for the picture: how many sing, then for each its note and how loud it is right now
    void tell(int m) {
        if (!on_ || (say_ -= m) > 0) return;
        say_ = (long)(sr_ / 40); dr_[0] = (float)was_; dr_[1] = (float)dsp::clamp(loud_, 0, 1);
        for (int i = 0; i < NB; i++) dr_[2 + i] = i < was_ ? (float)(std::floor(dsp::clamp(z_[i].note, 0, 150)) + .99 * dsp::clamp(z_[i].amp * .8, 0, 1)) : 0;
        seq_++;
    }

    struct Ev { int16_t next = -1, who = 0; float a = 0, b = 0, c = 0, d = 0; };
    std::array<Ev, 4096> ev_{}; int16_t head_[CT] = {};
    std::array<Glide, kN> g_; Singer z_[NB];
    alignas(16) float r1_[NB] = {}, i1_[NB] = {}, r2_[NB] = {}, i2_[NB] = {}, rr_[NB] = {}, ri_[NB] = {}, cn_[NB] = {}, gl_[NB] = {}, gr_[NB] = {}, fl_[NB] = {}, fr_[NB] = {};
    float oL_[CT] = {}, oR_[CT] = {}, oS_[CT] = {};
    SpaceRoom room_; dsp::Svf lpL_, lpR_, farL_, farR_, hz_[2]; dsp::Noise nz_; SongNotes notes_;
    int keys_[16] = {}, nk_ = 0, hk_[16] = {}, held_ = 0, last_ = 60, was_ = 0, pos_ = CT, seedNow_ = 1;
    bool on_ = false, hush_ = false, rolling_ = false, auto_ = false, fromKey_ = false, ownKeys_ = true, bassOnly_ = false;
    int song_ = 0, turn_ = 0, pat_ = 0; double rate_ = 16, div_ = .25;
    double lev_ = 0, vel_ = .8, velT_ = .8, t_ = 0, pumpG_ = 1, hazeG_ = 0, loud_ = 0, gain_ = 1, space_ = 0, kc_ = .01, pmSt_ = 0, keyBeat_ = 0;
    double base_ = 0, bpf_ = 120 / (60 * 48000.0); long at_ = 0, say_ = 0;
    float dr_[64] = {}; uint32_t seq_ = 0;
};

}  // namespace
REGISTER_AL_INSTRUMENT("cicad", Cicadas);

}  // namespace inst
}  // namespace al
