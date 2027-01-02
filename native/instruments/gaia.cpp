// SPDX-License-Identifier: GPL-3.0-or-later
// Gaia ('gaia', 31 Dec 2026, Ilja's picks): the Earth as an instrument. Five sources, all worked out, none recorded
// (core/earth.h): the Earth's slow ringing, whistlers, the Schumann resonances, singing bowls, the hydrogen line.
// Each note is a bank of partials, each a turning pair of numbers (no table, no aliasing below the top, which is left out).
// By night another source can take over (Night source). Ceremony (core/ceremony.h) adds a place, a drone, bells, counting and voices.
// A note sustains while its key is down; on top of that it is struck and rings down.
// Time: everything is counted from the note's own start in pieces of 32 samples, so an export is what was heard and the
// same for every block size.
#include <array>
#include <cstring>
#include "../dsp/al_dsp.h"
#include "../engine/core/ceremony.h"
#include "../engine/core/earth.h"
#include "../engine/core/song_notes.h"
#include "space.h"
#include "inst_dsp.h"
#include "instrument.h"

namespace al {
namespace inst {
namespace {

constexpr int CT = 32, NV = 12, NP = 12;   // 6 modes, each as two that beat
enum K { ATT, REL, RING, MOVE, BRIGHT, SUN, UTC, DATE, LAT, LON, CUT, WIDTH, SPACE, TUNE, FINE, VSENS, PULL, GAIN, NSPACE, DAYBARS, TURN, TBRIGHT, TMOVE, TSPACE, PULSE, kN };
struct CereDial { const char *key, *label, *unit; double min, max, def; };
constexpr CereDial kCere[] = {{"samt", "Place amount", "%", 0, 100, 45}, {"ssize", "Place size", "%", 40, 200, 100}, {"dlev", "Drone level", "%", 0, 100, 50}, {"doct", "Drone octave", "", -2, 2, 0},
    {"blev", "Bell level", "%", 0, 100, 50}, {"bbars", "Bell every", "bars", 1, 64, 4}, {"clev", "Count level", "%", 0, 100, 50}, {"bead", "Beads", "%", 0, 100, 20}, {"flev", "Drum level", "%", 0, 100, 50}, {"voices", "Voices", "%", 0, 100, 0}};

struct Partial { float x = 1, y = 0, c = 1, s = 0, amp = 0, to = 0; };
struct Voice {
    int pitch = -1; bool on = false, held = false; double vel = 0, t = 0, env = 0; uint32_t age = 0, noise = 1;
    Partial p[2][NP]; dsp::Svf band[2];   // the source by day and by night
    float white() { noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; return (float)(int32_t)noise * 4.6566e-10f; }
};

class Gaia : public Instrument {
public:
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = [] { std::vector<ParamInfo> v = {
            {"att", "Attack", "s", .001, 20, .4}, {"rel", "Release", "s", .02, 30, 2.5}, {"ring", "Ring time", "s", .1, 30, 4}, {"move", "Movement", "%", 0, 100, 40},
            {"bright", "Partials", "%", 0, 100, 60}, {"sun", "Night darker", "%", 0, 100, 0}, {"utc", "Time of day", "h", 0, 24, 12}, {"date", "Day of year", "", 1, 365, 80},
            {"lat", "Latitude", "", -90, 90, 50}, {"lon", "Longitude", "", -180, 180, 0}, {"cut", "Cutoff", "Hz", 100, 20000, 9000}, {"width", "Width", "%", 0, 100, 70},
            {"space", "Space", "%", 0, 100, 30}, {"tune", "Tune", "st", -24, 24, 0}, {"fine", "Fine", "ct", -100, 100, 0}, {"vsens", "Velocity", "%", 0, 100, 50},
            {"pull", "Song tuning", "%", 0, 100, 0}, {"gain", "Volume", "dB", -24, 12, 0},
            {"nspace", "Night space", "%", 0, 100, 60}, {"daybars", "Day lasts", "bars", 4, 512, 64}, {"turn", "Globe turn", "", -180, 180, 0},
            {"tbright", "Turn to brightness", "%", -100, 100, 60}, {"tmove", "Turn to movement", "%", -100, 100, 40}, {"tspace", "Turn to space", "%", -100, 100, 0}, {"pulse", "7.83 Hz pulse", "%", 0, 100, 0}};
            for (const CereDial& c : kCere) v.push_back({c.key, c.label, c.unit, c.min, c.max, c.def});
            return v; }();
        return P;
    }
    Gaia() { for (const ParamInfo& q : params()) vals_[q.key] = q.def; }   // every number exists: a live change never allocates
    void setText(const std::string& key, const std::string& v) override { 
        if (key == "source") src_ = earth::sourceOf(v);
        else if (key == "nsource") night_ = v.empty() || v == "off" ? -1 : earth::sourceOf(v);
        else if (key == "clock") fromSong_ = earth::fromSong(v);
        else cere_.set.text(key, v);
    }
    void setJson(const JValue& o) override { Params q; q.v = o; notes_.read(q); cere_.set.songRoot = notes_.root; Instrument::setJson(o); }
    bool restsExact() const override { return !cere_.set.on; }   // Ceremony sounds without a key held
    bool liveText(const std::string& key, const std::string&) const override { return key == "source" || key == "tone" || key == "clock" || key == "spin" || key == "spinrate" || key == "body"; }
    void follow(const Instrument& main) override { const Gaia& g = static_cast<const Gaia&>(main); src_ = g.src_; night_ = g.night_; fromSong_ = g.fromSong_; }   // a lane sings only its own notes: no second Ceremony
    void songBeat(double beat, double bpf, bool rolling) override { beat_ = beat; bpf_ = bpf; rolling_ = rolling; at_ = 0; }
    int drRead(float* o, uint32_t& seq) const override { if (!seq_) return 0; seq = seq_; std::memcpy(o, dr_, sizeof dr_); return 5; }

protected:
    void reset() override {
        for (Voice& v : v_) v = Voice(); pos_ = CT; room_.prepare(sr_); cere_.prepare(sr_); pitchModReset(); settle(); clock_ = 0; pmSt_ = 0; seq_ = 0; say_ = 0; at_ = 0; beat_ = 0; rolling_ = false; kc_ = 1 - std::exp(-1 / (.01 * sr_));
    }
    void settle() override { gain_ = gainT(); space_ = p("space") / 100; utc_ = utcNow(); fc_ = cutT(); lp_[0].reset(); lp_[1].reset(); }
    void onNoteOn(int pitch, double vel) override {
        Voice* v = nullptr;
        for (Voice& q : v_) if (q.on && q.pitch == pitch && q.held) v = &q;
        if (!v) for (Voice& q : v_) if (!q.on) { v = &q; break; }
        if (!v) { v = &v_[0]; for (Voice& q : v_) if ((!q.held && v->held) || (q.held == v->held && q.age < v->age)) v = &q; }
        const double keep = v->on && v->pitch == pitch ? v->env : 0;
        *v = Voice(); v->pitch = pitch; v->on = v->held = true; v->vel = vel; v->env = keep; v->age = ++ages_; v->noise = 0x9e3779b9u ^ (uint32_t)(pitch * 2654435761u);
        for (int l = 0; l < 2; l++) for (int i = 0; i < NP; i++) { const double a = 2.399963 * (i + 5 * l); v->p[l][i].x = (float)std::cos(a); v->p[l][i].y = (float)std::sin(a); }
    }
    void onNoteOff(int pitch) override { for (Voice& v : v_) if (v.on && v.held && v.pitch == pitch) v.held = false; }
    void onAllOff() override { for (Voice& v : v_) { v.held = false; v.on = false; } }

    void renderSpan(float* L, float* R, int n) override {
        double send[CT], ret[CT];
        for (int i = 0; i < n;) {
            bool any = false; for (const Voice& v : v_) any = any || v.on;
            if (!any && pos_ >= CT && !room_.ringing() && !cere_.set.on && !cere_.sounding()) { for (int k = i; k < n; k++) { L[k] = R[k] = 0; pitchMod(sr_); } pmSt_ = 0; settle(); return; }
            if (pos_ >= CT) tick();
            const int m = std::min(n - i, CT - pos_);
            const double gt = gainT();
            for (int k = 0; k < m; k++) {
                L[i + k] = oL_[pos_ + k]; R[i + k] = oR_[pos_ + k]; send[k] = .5 * (oL_[pos_ + k] + oR_[pos_ + k]);
                space_ += (spaceT_ - space_) * kc_; ret[k] = space_ < 1e-5 ? 0 : space_ * 2;
            }
            double pm = 1; for (int k = 0; k < m; k++) pm = pitchMod(sr_);
            pmSt_ = pm == 1 ? 0 : 12 * std::log2(pm);
            room_.process(send, ret, L + i, R + i, m);
            if (cere_.set.on || cere_.sounding()) {
                ceremony::Settings& q = cere_.set; q.placeAmt = p("samt") / 100; q.placeSize = p("ssize") / 100; q.droneLev = p("dlev") / 100; q.droneOct = p("doct"); q.bellLev = p("blev") / 100; q.bellBars = p("bbars");
                q.countLev = p("clev") / 100; q.bead = p("bead") / 100; q.drumLev = p("flev") / 100; q.voices = p("voices") / 100;
                cere_.process(L + i, R + i, m, beat_ + (double)at_ * bpf_, bpf_, rolling_, tuning());
            }
            for (int k = 0; k < m; k++) { gain_ += (gt - gain_) * kc_; L[i + k] *= (float)gain_; R[i + k] *= (float)gain_; }
            pos_ += m; i += m; at_ += m;
            if ((say_ -= m) <= 0) { say_ = (long)(sr_ / 25); double e = 0; for (const Voice& v : v_) if (v.on) e = std::max(e, v.env); dr_[0] = (float)e; dr_[1] = (float)fc_; dr_[2] = (float)utc_;
                const ceremony::Round q = cere_.set.on && rolling_ ? ceremony::roundAt(beat_ + (double)at_ * bpf_, cere_.set.count, cere_.set.unit) : ceremony::Round{0, 0}; dr_[3] = (float)q.at; dr_[4] = (float)q.done; seq_++; }
        }
    }

private:
    double gainT() const { return std::pow(10.0, p("gain") / 20); }
    double utcNow() const { return fromSong_ ? earth::songUtc(beat_ + (rolling_ ? (double)at_ * bpf_ : 0), p("daybars"), p("lon")) : p("utc"); }
    double light() const { return earth::daylight(p("date"), utc_, p("lat"), p("lon")); }
    // how far the globe is turned by hand, -1 .. 1
    double turned() const { return p("turn") / 180; }
    double cutT() const { return std::min(20000.0, std::max(60.0, earth::dayCut(p("cut"), p("sun") / 100, light()) * std::exp2(2.5 * turned() * p("tbright") / 100))); }

    // one source of a voice for 32 samples
    void layer(Voice& v, int l, int src, double f0, double loud, double beatAm, double move, double bright, double width) {
        const earth::Modes& M = earth::modes(src);
        if (src == earth::Whistlers) { const double m = 1 + 3 * std::exp(-v.t / (.12 + .5 * move)); f0 *= m * m; }   // it falls in from above
        const double am = src == earth::Schumann ? 1 - (.35 + .65 * move) * (.5 - .5 * std::cos(6.283185307 * earth::kSchumann * v.t)) : 1;
        float from[NP], to[NP];
        for (int i = 0; i < NP; i++) {
            Partial& q = v.p[l][i]; const int j = i / 2, side = i & 1;
            double a = 0, f = 0;
            if (j < M.n) {
                f = f0 * M.r[j] * (1 + (side ? 1 : -1) * move * (.0012 + .0004 * j));   // two that lie close beat slowly
                const double struck = .9 * std::exp(-6.9 * v.t / (p_[RING] * M.d[j]));
                a = loud * M.a[j] * (j ? bright * 1.4 : 1) * (.62 + struck) * .5 * am * beatAm;
                if (f > .45 * sr_) a = 0;
            }
            const double w = 6.283185307 * std::min(f, .45 * sr_) / sr_; q.c = (float)std::cos(w); q.s = (float)std::sin(w);
            from[i] = q.amp; to[i] = (float)a; q.amp = (float)a;
            const float r = q.x * q.x + q.y * q.y, fix = 1.5f - .5f * r; q.x *= fix; q.y *= fix;   // the turn stays a circle
        }
        float noiseA = 0;
        if (src == earth::Radio) { v.band[l].set(std::min(f0, .4 * sr_), 25, sr_); noiseA = (float)(loud * (.25 + .5 * move)); }
        for (int i = 0; i < NP; i++) {
            if (from[i] == 0 && to[i] == 0) continue;
            Partial& q = v.p[l][i]; const float side = (float)((i & 1 ? 1 : -1) * width * .7); const float gl = 1 - side, gr = 1 + side, da = (to[i] - from[i]) / CT;
            float a = from[i], x = q.x, y = q.y;
            for (int k = 0; k < CT; k++) { const float nx = x * q.c - y * q.s; y = x * q.s + y * q.c; x = nx; a += da; const float o = a * y; oL_[k] += o * gl; oR_[k] += o * gr; }
            q.x = x; q.y = y;
        }
        if (noiseA > 0) for (int k = 0; k < CT; k++) { v.band[l].tick(v.white()); const float o = (float)v.band[l].bandNorm() * noiseA; oL_[k] += o; oR_[k] += o; }
    }

    void tick() {
        const auto& P = params(); for (int i = 0; i < kN; i++) p_[i] = p(P[i].key);   // the first kN; Ceremony reads its own
        const double dt = CT / sr_;
        utc_ = utcNow();
        spaceT_ = std::max(0.0, std::min(1.0, p_[SPACE] / 100 + p_[NSPACE] / 100 * .5 * (1 - light()) + turned() * p_[TSPACE] / 100));
        std::memset(oL_, 0, sizeof oL_); std::memset(oR_, 0, sizeof oR_);
        const double move = std::max(0.0, std::min(1.0, p_[MOVE] / 100 + turned() * p_[TMOVE] / 100)), pulse = p_[PULSE] / 100, bright = p_[BRIGHT] / 100, width = p_[WIDTH] / 100, vs = p_[VSENS] / 100;
        const double nightLight = light();
        for (Voice& v : v_) {
            if (!v.on) continue;
            v.t += dt;
            // held: up to 1 in Attack; let go: 60 dB down in Release
            if (v.held) v.env = std::min(1.0, v.env + dt / std::max(.001, p_[ATT])); else v.env *= std::exp(-6.9 * dt / p_[REL]);
            if (!v.held && v.env < 1e-4) { v.on = false; continue; }
            double key = tuned(v.pitch) + pmSt_ + p_[TUNE] + p_[FINE] / 100;
            const double loud = v.env * (1 - vs * (1 - v.vel)) * .2, beatAm = 1 - pulse * (.5 - .5 * std::cos(6.283185307 * earth::kSchumann * v.t));
            for (int l = 0; l < 2; l++) {
                const int src = l ? night_ : src_; const double part = night_ < 0 ? (l ? 0 : 1) : std::sqrt(l ? 1 - nightLight : nightLight);
                if (src >= 0) layer(v, l, src, 440 * std::exp2((key - 69) / 12), loud * part, beatAm, move, bright, width);
            }
        }
        // the sun: darker by night at the place set
        fc_ += (cutT() - fc_) * (1 - std::exp(-dt / .03));
        for (int c = 0; c < 2; c++) lp_[c].set(std::min(fc_, .45 * sr_), .7, sr_);
        for (int k = 0; k < CT; k++) { lp_[0].tick(oL_[k]); lp_[1].tick(oR_[k]); oL_[k] = (float)lp_[0].lp; oR_[k] = (float)lp_[1].lp; }
        pos_ = 0; clock_ += CT;
    }

    std::array<Voice, NV> v_{}; int src_ = earth::Ring, night_ = -1, pos_ = CT; bool fromSong_ = true, rolling_ = false; double beat_ = 0, bpf_ = 0, utc_ = 12, spaceT_ = .3; long at_ = 0, say_ = 0; float dr_[5] = {}; uint32_t seq_ = 0; uint32_t ages_ = 0; long clock_ = 0;
    double p_[kN] = {}, gain_ = 1, space_ = 0, fc_ = 9000, kc_ = .01, pmSt_ = 0;
    float oL_[CT] = {}, oR_[CT] = {};
    SpaceRoom room_; dsp::Svf lp_[2]; ceremony::Ceremony cere_; SongNotes notes_;
};

}  // namespace
REGISTER_AL_INSTRUMENT("gaia", Gaia);

}  // namespace inst
}  // namespace al
