// SPDX-License-Identifier: GPL-3.0-or-later
// Throat ('thrt', 25 Dec 2026, Ilja's pick I5): a voice that is built, not recorded. Vocal folds push air into a throat, and what the tongue,
// the lips, the soft palate and the size of the throat make of it is worked out as the wave in the tube itself (engine/core/tract.h), 44 pieces
// of it, forwards and backwards. Nothing in here is a formant filter: the vowels come out because the tube has that shape.
//
//   - the folds: the four-number model of the glottal flow, from pressed to breathy, as band-limited tables (engine/core/glottis.h); while
//     they stand open the throat loses more, and the breath hisses in time with them; Rasp lets the false folds above join in every second cycle;
//   - where the tube gets very narrow the air hisses there (s, sh), and hisses with the place's own resonances;
//   - tongue, lips and palate move like weights on springs; Says gives them words (engine/core/mouth_words.h);
//   - the tube has its own clock, so a throat of any length from 5 to 50 cm is exact and can be turned while it sings; it is played out through a
//     2:1 filter and a windowed-sinc read. So the sound is the same at every sample rate too;
//   - Singers: up to five, each with its own throat, pitch, vibrato and place.
//   - with words on its track it sings them (vox.h): every singer has a line of its own there, and none of the voices below plays.
// A voice renders in pieces of 32 samples (64 at 96 kHz) from its own first sample: the same bits for every block size.
#include <array>
#include <cstring>
#include "../dsp/al_dsp.h"
#include "../dsp/al_widesinc.h"
#include "../dsp/al_halfband.h"
#include "../dsp/al_v2.h"
#include "../engine/core/glottis.h"
#include "../engine/core/mouth_words.h"
#include "space.h"
#include "inst_dsp.h"
#include "instrument.h"
#include "vox.h"

namespace al {
namespace inst {
namespace {

constexpr int CMAX = 128, NV = 8, VOICES = 6, CHOIR = 5, RING = 512;

enum K { FRONT, OPEN, LIPS, TIP, NOSE, SQZ, SIZE, WALLS, SLIDE, KEYF, PRESS, VOICE, BREATH, RASP, HUMAN, VIB, VRATE, VDEL, SINGERS, SPREAD, WIDTH, TALK, TRATE, CUT, SUB, ATT, DEC, SUS, REL, GLIDE, SCOOP, SPACE, VSENS, SEED, TUNE, FINE, GAIN, kN };
struct Glide { double v = 0, t = 0; void go(double c) { v = t + (v - t) * c; if (std::fabs(v - t) < 1e-9) v = t; } };
struct Now { double v[kN]; int ct = 32; int word = 0; bool once = false; double pmSt = 0, sr = 48000, wordSec = 1; const KeyGlide* kg = nullptr; };

struct Rand { uint32_t s = 1; uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; } float uni() { return (float)(int32_t)next() * 4.656612873e-10f; } };

struct Singer {
    tract::Tube tube; al::dsp::Half half; float ring[RING] = {}; int w = 0; double rd = 0;       // rd: where the next output sample lies behind the newest
    double ph = 0, inc = 0, vph = 0, drift = 0, driftT = 0, jit = 0, amp = 1, detune = 0, longer = 1, back = .95; long cyc = 0; Rand r; float lp = 0, hp = 0; float gl = 0, gr = 0; bool on = false; float rasp = 0; double driftT_ = 0;
    double had = 0;                                               // samples of the ring made beyond the reading place
};

struct Voice {
    bool on = false, rel = false, kill = false; int key = 60; double vel = .8; unsigned long born = 0;
    KeyPath kp{}; double t = 0, L = 1, killG = 1, note = 60, noteT = 60, size = 17, press = .4, breath = 0, rasp = 0, amp = 0, hiss = 0; bool fresh = true;
    int nSing = 1, sect = tract::NS; bool light = false; tract::Limbs limbs; Singer s[CHOIR]; uint32_t seed = 1;
    double f1[2][2] = {}, g = 0, subPh = 0, subInc = 0, subG = 0, out = 0; int pos = CMAX; float oL[CMAX] = {}, oR[CMAX] = {};

    double sizeNow(const Now& N) const { return dsp::clamp(N.v[SIZE] * std::exp2(-(note - 57) / 12 * N.v[KEYF] / 100), 4, 60); }
    void begin(const Now& N, int ky, double vl, unsigned long b, double fromNote, double to) {
        on = true; rel = kill = false; key = ky; vel = vl; born = b; t = 0; killG = 1; noteT = to; note = fromNote - N.v[SCOOP]; if (N.v[SCOOP] == 0) note = fromNote; pos = CMAX; fresh = true; limbs.first = true;
        L = 1; amp = 0; subPh = subInc = subG = 0; std::memset(f1, 0, sizeof f1); seed = tract::dice((uint32_t)b * 2654435761u + (uint32_t)N.v[SEED]);
        nSing = std::max(1, std::min(CHOIR, (int)std::lround(N.v[SINGERS]))); size = sizeNow(N); press = N.v[PRESS] / 100;
        // one or two singers: 44 pieces at twice the rate (the tube's clock between 73 and 150 kHz). A choir: half as many at half the rate, a quarter of the work each
        light = nSing > 2; sect = light ? (size < 17.5 ? tract::NS / 2 : size > 35 ? tract::NS * 2 : tract::NS) : size < 10.5 ? tract::NS / 2 : size > 21 ? tract::NS * 2 : tract::NS;
        static const double off[CHOIR][CHOIR] = {{0}, {-1, 1}, {0, -1, 1}, {-.4, .4, -1, 1}, {0, -.55, .55, -1, 1}};
        for (int i = 0; i < nSing; i++) {
            Singer& q = s[i]; q.tube.begin(sect); q.half.reset(); std::memset(q.ring, 0, sizeof q.ring); q.w = 0; q.rd = 0; q.had = 0; q.on = true; q.r.s = tract::dice(seed + (uint32_t)i * 77 + 5) | 1; q.cyc = 0; q.lp = q.hp = 0; q.rasp = 0; q.back = .95;
            q.ph = nSing == 1 ? .3 : std::fabs(q.r.uni()); q.inc = 0; q.vph = std::fabs(q.r.uni()) * (i > 0); q.drift = q.driftT = q.r.uni(); q.jit = 0; q.amp = 1;
            const double o = off[nSing - 1][i]; q.detune = o; q.longer = 1 + .07 * N.v[SPREAD] / 100 * (nSing == 1 ? 0 : (i & 1 ? 1 : -1) * std::fabs(o)); q.gl = q.gr = 0;
        }
    }

    // one singer's sound for this piece, added to left and right
    void sing(const Now& N, Singer& q, int who, const double* w, double longer, double f, double srcA, double srcG, float* oneOut) {
        const int CT = N.ct;
        const auto& G = glottis::Tables::get(); const auto& FK = al::dsp::WideKernel::get();
        const double cm = size * longer * q.longer, rate = tract::rateOf(sect) * tract::kCm / cm, r = rate / (light ? 1 : 2) / N.sr;   // ring samples an output sample
        (void)who; const double need = r * CT + 17 - q.had; const int n = std::max(0, (int)std::ceil(need)); const int steps = light ? n : n * 2;
        if (n) {
            const double h = N.v[HUMAN] / 100, i1 = std::min(.2, f / rate); if (q.inc == 0) q.inc = i1; const double di = (i1 - q.inc) / steps;
            q.tube.shape(w, limbs.at.nose, N.v[WALLS] / 100, steps);
            const double sh = dsp::clamp(1 - press, 0, 1) * (glottis::SHAPES - 1.001); const int si = (int)sh; const float su = (float)(sh - si);
            int m; G.pick(std::max(f, q.inc * rate), std::min(21000., rate * .45), m);
            const float a0 = (float)srcA, da = (float)((srcG - srcA) / steps), vo = (float)(N.v[VOICE] / 100), nz = (float)std::sqrt(rate / 90600), br = (float)(std::pow(N.v[BREATH] / 100, 1.5) * .55) * nz;
            // the narrow place hisses when it is a few millimetres wide, if air comes through
            const double A = q.tube.narrowA, tight = dsp::clamp((.13 - A) / .08, 0, 1) * dsp::clamp((A - .008) / .03, 0, 1), loudHiss = tight * tight * (.35 + .65 * (1 - limbs.voice)) * 1.5; const float h0 = (float)hiss_[who], dh = (float)((loudHiss - hiss_[who]) / steps); hiss_[who] = loudHiss;
            const float ra = (float)(N.v[RASP] / 100), voi = (float)limbs.voice, lpC = (float)(1 - std::exp(-dsp::TAU * 7000 / rate)), hpC = (float)(1 - std::exp(-dsp::TAU * 350 / rate)), rsC = (float)(1 - std::exp(-dsp::TAU * 900 / rate));
            float mb[2] = {0, 0};
            for (int i = 0; i < steps; i++) {
                q.inc += di; q.ph += q.inc * (1 + q.jit);
                if (q.ph >= 1) {                                     // the folds clap shut: every cycle is a little different
                    q.ph -= 1; q.cyc++; q.jit = h * .012 * q.r.uni() + ra * .05 * q.r.uni(); q.amp = 1 - h * .09 * std::fabs(q.r.uni()) - ra * .3 * std::fabs(q.r.uni());
                }
                const float open = G.open(si, su, q.ph), a = a0 + da * i, no = q.r.uni();
                q.lp += (no - q.lp) * lpC; q.hp += (q.lp - q.hp) * hpC; const float air = q.lp - q.hp;
                if (ra > 0) { const float to = 1 - ra * .85f * (.5f + .5f * (float)COS((q.cyc & 1) * .5 + q.ph * .5)) * (q.cyc % 5 == 4 ? .5f : 1.f); q.rasp += (to - q.rasp) * rsC; }
                const float voiced = G.read(si, su, m, q.ph) * (float)q.amp * vo * voi * (ra > 0 ? q.rasp : 1.f);
                const float in = a * (voiced + (air * br + no * ra * ra * .02f * nz) * (.25f + .95f * open * vo * voi + (1 - vo * voi) * .6f));
                const float y = q.tube.step(in, (float)q.back - .16f * open * voi, a > 0 ? (h0 + dh * i) * a * air * nz * (1 - .5f * voi * vo * open) : 0.f);
                if (light) { q.w = (q.w + 1) & (RING - 1); q.ring[q.w] = y; }
                else { mb[i & 1] = y; if (i & 1) { q.w = (q.w + 1) & (RING - 1); q.ring[q.w] = (float)q.half.down(mb[0], mb[1]); } }
            }
            q.had += n;
        }
        for (int i = 0; i < CT; i++) { q.had -= r; oneOut[i] = FK.read(q.ring, RING - 1, q.w, q.had); }
    }
    static double COS(double turns) { return std::cos(dsp::TAU * turns); }
    double hiss_[CHOIR] = {};

    void tick(const Now& N) {
        const int CT = N.ct; pos = CMAX - CT; const double dt = CT / N.sr;
        if (N.kg && t >= .4) N.kg->go(kp, note, noteT, 1 - std::exp(-dt * 5 / std::max(.0005, N.v[GLIDE])));   // (Scoop stays a scoop)
        else note += (noteT - note) * (1 - std::exp(-dt * 5 / std::max(.0005, std::max(N.v[GLIDE], N.v[SCOOP] != 0 && t < .4 ? .09 : 0.)))); if (std::fabs(noteT - note) < 1e-4) note = noteT;
        const double sz = sizeNow(N); size += (sz - size) * (1 - std::exp(-dt / .02));
        // where the mouth wants to be: the dials, and as much of the word as Talk says
        tract::Mouth to; to.front = N.v[FRONT] / 100; to.open = N.v[OPEN] / 100; to.lips = N.v[LIPS] / 100; to.tip = N.v[TIP] / 100; to.nose = N.v[NOSE] / 100; to.squeeze = N.v[SQZ] / 100; double vo = 1;
        if (const double k = N.v[TALK] / 100; k > 0) {
            tract::Mouth m; double mv = 1; double x = t / std::max(.03, N.wordSec); if (N.once) x = std::min(x, .7999); tract::say(N.word, x, seed, m, mv);
            auto mix = [k](double& a, double b) { a += (b - a) * k; }; mix(to.front, m.front); mix(to.open, m.open); mix(to.lips, m.lips); to.tip = std::max(to.tip, m.tip * k); to.nose = std::max(to.nose, m.nose * k); vo = 1 + (mv - 1) * k;
        }
        limbs.go(to, vo, .1 + 1.8 * std::pow(N.v[SLIDE] / 100, 1.5) * 1.6, dt);
        double w[tract::MAXS]; const double longer = tract::widths(limbs.at, w, sect);
        // the level
        const double sus = N.v[SUS] / 100, att = N.v[ATT];
        if (rel) L *= std::exp(-6.9 * dt / std::max(.004, N.v[REL]));
        else if (t > att || L < sus) L = sus + (L - sus) * std::exp(-dt / (L < sus ? .03 : std::max(.003, N.v[DEC] / 3)));
        if (kill) killG = std::max(0.0, killG - dt / .008);
        const double up = dsp::clamp((t + dt) / std::max(.0014, att), 0, 1), vs = N.v[VSENS] / 100;
        const bool still = rel && L < 2e-5, last = killG <= 0 || (still && (stillFor_ += dt) > .06 + size * .004 * (1 + 20 * N.v[WALLS] / 100)); if (!still) stillFor_ = 0;
        const double lev = L * up * up * (3 - 2 * up) * (1 - vs * .8 * (1 - vel)), a0 = fresh ? 0 : amp;
        press += (dsp::clamp(N.v[PRESS] / 100 + vs * .3 * (vel - .8), 0, 1) - press) * (1 - std::exp(-dt / .015));   // a louder voice is a more pressed one
        double most = 0;
        std::memset(oL, 0, sizeof oL); std::memset(oR, 0, sizeof oR);
        for (int i = 0; i < nSing; i++) {
            Singer& q = s[i]; const double h = N.v[HUMAN] / 100;
            if ((q.driftT_ -= dt) <= 0) { q.driftT_ = .12 + .3 * std::fabs(q.r.uni()); q.driftT = q.r.uni(); } q.drift += (q.driftT - q.drift) * (1 - std::exp(-dt / .18));
            q.vph += dt * N.v[VRATE] * (1 + .06 * q.detune * (nSing > 1) + .08 * h * q.drift); q.vph -= std::floor(q.vph);
            const double vin = dsp::clamp((t - N.v[VDEL]) / .35, 0, 1), vib = N.v[VIB] / 100 * vin * std::sin(dsp::TAU * q.vph);
            const double st = note + N.v[TUNE] + N.v[FINE] / 100 + N.pmSt + vib + q.detune * N.v[SPREAD] / 100 * .28 * (nSing > 1) + h * .14 * q.drift, f = 440 * std::pow(2.0, (st - 69) / 12);
            if (fresh) hiss_[i] = 0;
            float o[CMAX]; sing(N, q, i, w, longer, f, a0 * (1 - .08 * vib), lev, o);
            const double pan = nSing > 1 ? q.detune * N.v[WIDTH] / 100 * .85 : 0; const float gl = (float)(std::sqrt((1 - pan) / nSing)), gr = (float)(std::sqrt((1 + pan) / nSing)); if (fresh) { q.gl = gl; q.gr = gr; }
            const float dl = (gl - q.gl) / CT, dr = (gr - q.gr) / CT;
            for (int k = 0; k < CT; k++) { q.gl += dl; q.gr += dr; oL[pos + k] += o[k] * q.gl; oR[pos + k] += o[k] * q.gr; }
            q.gl = gl; q.gr = gr;
        }
        // a calm low-pass, the pure tone below, the fade of a stolen voice
        const double fc = dsp::clamp(N.v[CUT], 60, std::min(20000.0, .42 * N.sr)), gT = std::tan(dsp::PI * fc / N.sr); if (fresh) g = gT; const double dg = (gT - g) / CT, k0 = out, k1 = killG * killG * (3 - 2 * killG); if (fresh) out = k1;
        const double sT = lev * N.v[SUB] / 100 * .5, si = 440 * std::pow(2.0, (note + N.v[TUNE] + N.v[FINE] / 100 + N.pmSt - 69) / 12) / N.sr; if (subInc <= 0) subInc = si; const double ds = (sT - subG) / CT, dsi = (si - subInc) / CT;
        const double topG = fc > 17000 ? 1 : 0; topG_ += (topG - topG_) * (fresh ? 1 : .2);
        for (int c = 0; c < 2; c++) {
            double G = g, s1 = f1[c][0], s2 = f1[c][1]; float* o = (c ? oR : oL) + pos;
            for (int i = 0; i < CT; i++) { G += dg; const double x = o[i], d = 1 / (1 + G * (G + 1.5)), v3 = x - s2, v1 = d * (s1 + G * v3), v2 = s2 + G * v1; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; o[i] = (float)(v2 + (x - v2) * topG_); }
            f1[c][0] = dsp::flush(s1); f1[c][1] = dsp::flush(s2);
        }
        for (int i = 0; i < CT; i++) { subInc += dsi; subPh += subInc; if (subPh >= 1) subPh -= 1; subG += ds; const float su = subG > 1e-9 ? (float)(subG * std::sin(dsp::TAU * subPh)) : 0.f, k = (float)(k0 + (k1 - k0) * (i + 1) / CT); float &l = oL[pos + i], &rr = oR[pos + i]; l = (l + su) * k; rr = (rr + su) * k; most = std::max(most, (double)std::fabs(l)); }
        g = gT; subG = sT; subInc = si; out = k1; amp = lev; heard = heard * .9 + most * .1;
        t += dt; fresh = false; if (last) on = false;
    }
    double stillFor_ = 0, topG_ = 1, heard = 0;
};

const char* kDiv[] = {"off", "4", "2", "1", "1/2", "1/4", "1/8", "1/16"};
const double kDivB[] = {0, 16, 8, 4, 2, 1, .5, .25};

class ThroatInst : public Instrument {
public:
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = {
            {"front", "Tongue front", "%", 0, 100, 20}, {"open", "Tongue low", "%", 0, 100, 85}, {"lips", "Lips", "%", 0, 100, 55}, {"tip", "Tongue tip", "%", 0, 100, 0}, {"nose", "Nose", "%", 0, 100, 0}, {"sqz", "Squeeze", "%", 0, 100, 0},
            {"size", "Size", "cm", 5, 50, 16}, {"walls", "Walls", "%", 0, 100, 15}, {"slide", "Slide", "%", 0, 100, 50}, {"keyf", "Size by key", "%", 0, 100, 15},
            {"press", "Press", "%", 0, 100, 55}, {"voice", "Voice", "%", 0, 100, 100}, {"breath", "Breath", "%", 0, 100, 18}, {"rasp", "Rasp", "%", 0, 100, 0}, {"human", "Human", "%", 0, 100, 35},
            {"vib", "Vibrato", "%", 0, 100, 20}, {"vrate", "Vibrato rate", "Hz", .1, 10, 5.4}, {"vdel", "Vibrato after", "s", 0, 4, .35},
            {"sing", "Singers", "", 1, 5, 1}, {"spread", "Spread", "%", 0, 100, 45}, {"width", "Width", "%", 0, 100, 70}, {"talk", "Talk", "%", 0, 100, 0}, {"trate", "Word time", "s", .05, 16, 1},
            {"cut", "Bright", "Hz", 100, 20000, 20000}, {"sub", "Ground", "%", 0, 100, 0}, {"att", "Attack", "s", .001, 10, .03}, {"dec", "Decay", "s", .01, 10, .8}, {"sus", "Sustain", "%", 0, 100, 90}, {"rel", "Release", "s", .01, 15, .25},
            {"glide", "Glide", "s", 0, 4, .04}, {"scoop", "Scoop", "st", -12, 12, 0}, {"space", "Space", "%", 0, 100, 20}, {"vsens", "Velocity", "%", 0, 100, 50}, {"seed", "Singer", "", 1, 99, 1},
            {"tune", "Tune", "st", -24, 24, 0}, {"fine", "Fine", "ct", -100, 100, 0}, {"gain", "Volume", "dB", -24, 12, 0}};
        return P;
    }
    ThroatInst() { for (const ParamInfo& q : params()) vals_[q.key] = q.def; }
    void setText(const std::string& key, const std::string& v) override {
        if (key == "word") { int n; const tract::Word* W = tract::words(n); for (int i = 0; i < n; i++) if (v == W[i].id) word_ = i; }
        else if (key == "once") once_ = v == "once";
        else if (key == "tsync") { wordB_ = 0; for (int i = 0; i < 8; i++) if (v == kDiv[i]) wordB_ = kDivB[i]; }
        else if (key == "play") mono_ = v == "mono";
        else if (key == "vn") real(v);
    }
    bool liveText(const std::string& key, const std::string&) const override { return key == "word" || key == "once" || key == "tsync" || key == "play" || key == "vn"; }
    // ---- words (vox.h)
    void setJson(const JValue& o) override {
        Instrument::setJson(o); choir_.read(o, (int)std::lround(p("sing"))); placed_ = false; real(o["vn"].str());
        for (size_t i = 0; i < lines_.size(); i++) { lines_[i].take(i < choir_.parts.size() ? &choir_.parts[i] : nullptr); seat_[i] = Seat(); }
        for (size_t i = 0; i < keys_.size(); i++) { keys_[i].take(choir_.any() ? &choir_.parts[0] : nullptr, true); seat_[lines_.size() + i] = Seat(); }
    }
    void songLoop(double a, double b) override { if (a == loopA_ && b == loopB_) return; loopA_ = a; loopB_ = b; placed_ = false; }
    void songBeat(double beat, double bpf, bool rolling) override {
        if (!choir_.any()) return;
        const double due = u_ + (double)done_ * bpf_, round = loopB_ - loopA_; hand_ += (double)done_ * bpf_; bpf_ = bpf; done_ = 0;
        if (!rolling) { if (rolling_) { for (auto& l : lines_) l.stop(); ready_.stop(); } rolling_ = placed_ = false; u_ = beat; return; }
        rolling_ = true;
        if (placed_ && std::fabs(beat + turn_ - due) > .01) { if (round > 0 && std::fabs(beat + turn_ + round - due) < .01) turn_ += round; else placed_ = false; }
        if (!placed_) { turn_ = 0; placed_ = true; for (auto& l : lines_) l.place(beat, loopA_, loopB_); }
        u_ = beat + turn_;
        if (!ready_.idle() || ready_.due(beat, 2 * bpf * sr_)) stir();
        for (size_t i = 0; i < drawn(); i++) if (!lines_[i].idle() || lines_[i].nextBeat() - u_ < 2 * bpf * sr_) { stir(); break; }   // awake two seconds before a word
    }
    int drRead(float* o, uint32_t& seq) const override { if (!seq_) return 0; seq = seq_; std::memcpy(o, dr_, sizeof dr_); return kSay; }

protected:
    void reset() override {
        (void)glottis::Tables::get(); (void)al::dsp::WideKernel::get();
        for (Voice& v : v_) { v.on = false; v.pos = CMAX; }
        now_.ct = sr_ > 130000 ? 128 : sr_ > 65000 ? 64 : 32;             // pieces of the same length in time at every sample rate
        room_.prepare(sr_); pitchModReset(); settle(); age_ = 0; seq_ = 0; nh_ = 0; left_ = 0; pmSt_ = 0; say_ = 0; lastNote_ = -1;
    }
    void settle() override { const auto& P = params(); for (int i = 0; i < kN; i++) g_[i].v = g_[i].t = p(P[i].key); gain_ = gainT(); space_ = p("space") / 100; wet_ = space_ > 0; airNow_ = air_; airL_ = airR_ = 0; }
    void changed(const std::string& key) override { const auto& P = params(); for (int i = 0; i < kN; i++) if (P[i].key == key) { g_[i].t = p(key); return; } }

    void setExtra(const std::string& key, double v) override {   // how loud the lead, the doubles, the harmonies and the answers are, how sharp an s is, how exactly on the note, how far away all of them, how much air is on top of it all: percent
        static const char* const K[] = {"vlead", "vdbl", "vhar", "vans", "vess", "vtune", "vdist"};
        for (int i = 0; i < 7; i++) if (key == K[i]) mix_[i] = std::max(0.0, std::min(i < 5 ? 200.0 : 100.0, v)) / 100;
        if (key.size() > 3 && key.compare(0, 3, "vp.") == 0) choir_.move(key.c_str() + 3, v);   // "vp.<singer>.x" and ".y", while the hand places one: the score, and what sounds, stay
        if (key == "vair") air_ = std::max(0.0, std::min(100.0, v)) / 100;
    }
    void onNoteOnLen(int pitch, double vel, long len) override {
        if (!choir_.any()) { onNoteOn(pitch, vel); return; }
        const double u = u_ + (double)done_ * bpf_;
        if (len >= 0) { if (!choir_.holds(u - turn_)) onNoteOn(pitch, vel); return; }   // a note of a clip with words: its line sings it
        if (choir_.words.empty()) return;
        // a key played by hand sings: the word that is due while the song plays, else the next one
        size_t k = word2_ % choir_.words.size();
        if (rolling_) { double best = 1e18; for (size_t i = 0; i < choir_.words.size(); i++) { const double d = std::fabs(choir_.words[i].b - (u - turn_)); if (d < best) { best = d; k = i; } } }
        word2_ = k + 1;
        sung::Note n = choir_.words[k]; n.m = (float)pitch; n.loud = (float)(.42 + .55 * vel); n.late = 0; n.nps = 0; n.sung = true;
        sung::Line* to = &keys_[0]; for (auto& l : keys_) { if (l.key == pitch || l.idle()) { to = &l; break; } if (l.born < to->born) to = &l; }
        to->key = pitch; to->born = ++age_; to->keyDown(n, hand_ + (double)done_ * bpf_);
    }
    void onNoteOn(int pitch, double vel) override {
        for (int i = 0; i < nh_; i++) if (held_[i] == pitch) { for (int j = i + 1; j < nh_; j++) held_[j - 1] = held_[j]; nh_--; break; }
        if (nh_ < 32) held_[nh_++] = pitch;
        fill();
        const double at = tuned(pitch), was = lastNote_ >= 0 && nh_ > 1 && g_[GLIDE].t > .001 ? lastNote_ : at; lastNote_ = at;
        if (mono_) for (Voice& v : v_) if (v.on && !v.rel && !v.kill) { v.noteT = at; v.key = pitch; if (g_[GLIDE].t < .001) v.note = at; return; }
        int busy = 0; Voice* old = nullptr;
        for (Voice& v : v_) if (v.on && !v.kill) { if (v.key == pitch || mono_) { v.kill = true; continue; } busy++; if (!old || (v.rel && !old->rel) || (v.rel == old->rel && v.born < old->born)) old = &v; }
        if (busy >= VOICES && old) old->kill = true;
        Voice* b = nullptr; for (Voice& v : v_) if (!v.on && v.pos >= CMAX) { b = &v; break; }
        if (!b) { b = &v_[0]; for (Voice& v : v_) if (v.killG < b->killG) b = &v; }
        b->begin(now_, pitch, vel, ++age_, was, at);
    }
    void onNoteOff(int pitch) override {
        for (auto& l : keys_) if (l.key == pitch) { l.keyUp(hand_ + (double)done_ * bpf_); l.key = -1; }
        for (int i = 0; i < nh_; i++) if (held_[i] == pitch) { for (int j = i + 1; j < nh_; j++) held_[j - 1] = held_[j]; nh_--; break; }
        if (mono_ && nh_) { for (Voice& v : v_) if (v.on && !v.rel && !v.kill && v.key == pitch) { v.key = held_[nh_ - 1]; v.noteT = lastNote_ = tuned(v.key); if (g_[GLIDE].t < .001) v.note = v.noteT; } return; }
        for (Voice& v : v_) if (v.on && v.key == pitch) v.rel = true;
    }
    void onAllOff() override { for (auto& l : lines_) l.stop(); for (auto& l : keys_) { l.stop(); l.key = -1; } placed_ = false; nh_ = 0; for (Voice& v : v_) if (v.on) v.rel = v.kill = true; }

    void renderSpan(float* L, float* R, int n) override {
        double send[CMAX], ret[CMAX]; const int CT = now_.ct; const bool words = choir_.any();
        for (int i = 0; i < n;) {
            bool any = false; for (Voice& v : v_) any |= v.on || v.pos < CMAX;
            if (words && !any) { any = wPos_ < CMAX || !ready_.idle() || (rolling_ && ready_.due(u_ - turn_ + (double)done_ * bpf_, 2 * bpf_ * sr_)); for (size_t k = 0; k < drawn(); k++) any |= !lines_[k].idle() || (rolling_ && lines_[k].nextBeat() - (u_ + (double)done_ * bpf_) < 2 * bpf_ * sr_); for (auto& l : keys_) any |= !l.idle(); }
            if (!any && !room_.ringing()) { for (int q = i; q < n; q++) { L[q] = R[q] = 0; pitchMod(sr_); } left_ = 0; pmSt_ = 0; for (Glide& g : g_) g.v = g.t; done_ += n - i; return; }
            if (left_ <= 0) { look(); left_ = CT; }
            int m = std::min(n - i, left_);
            for (Voice& v : v_) if (v.on || v.pos < CMAX) m = std::min(m, v.pos < CMAX ? CMAX - v.pos : CT);
            if (words) { if (wPos_ >= CMAX) singWords(); m = std::min(m, CMAX - wPos_); }
            for (int q = 0; q < m; q++) L[i + q] = R[i + q] = 0;
            if (words) { for (int q = 0; q < m; q++) { L[i + q] = wL_[wPos_ + q]; R[i + q] = wR_[wPos_ + q]; } wPos_ += m; done_ += m; }
            for (Voice& v : v_) {
                if (v.pos >= CMAX) { if (!v.on) continue; fill(); v.tick(now_); }
                for (int q = 0; q < m; q++) { L[i + q] += v.oL[v.pos + q]; R[i + q] += v.oR[v.pos + q]; }
                v.pos += m;
            }
            double pm = 1; for (int q = 0; q < m; q++) pm = pitchMod(sr_);
            pmSt_ = pm == 1 ? 0 : 12 * std::log2(pm);
            for (int q = 0; q < m; q++) { wet_ += ((g_[SPACE].t > 0) - wet_) * kc_; send[q] = .7 * wet_ * wet_ * (L[i + q] + R[i + q]); space_ += (g_[SPACE].t / 100 - space_) * kc_; ret[q] = space_ < 1e-5 ? 0 : space_ * 1.2; }
            for (int q = 0; q < m; q += SpaceRoom::kChunk) room_.process(send + q, ret + q, L + i + q, R + i + q, std::min(SpaceRoom::kChunk, m - q));   // the room takes 64 at a time; above 130 kHz m is longer
            if (air_ > 0 || airNow_ > 0) {   // air: what lies above 6 kHz comes up by as much as 12 dB; at 0 nothing is touched
                const double k = 1 - std::exp(-dsp::TAU * 6000 / sr_);
                for (int q = 0; q < m; q++) {
                    airNow_ += (air_ - airNow_) * kc_; airL_ += k * (L[i + q] - airL_); airR_ += k * (R[i + q] - airR_);
                    L[i + q] += (float)(3 * airNow_ * (L[i + q] - airL_)); R[i + q] += (float)(3 * airNow_ * (R[i + q] - airR_));
                }
                if (air_ <= 0 && airNow_ < 1e-4) airNow_ = airL_ = airR_ = 0;
            }
            const double gt = gainT();
            for (int q = 0; q < m; q++) { gain_ += (gt - gain_) * kc_; L[i + q] *= (float)gain_; R[i + q] *= (float)gain_; }
            if (!words) done_ = 0;
            i += m; left_ -= m; tell(m);
        }
    }

private:
    double gainT() const { static const std::string k = "gain"; return std::pow(10.0, p(k) / 20) * .28; }   // read while it plays: no string made each time
    void look() { const double c = std::exp(-now_.ct / (.012 * sr_)); kc_ = 1 - std::exp(-1 / (.01 * sr_)); for (Glide& g : g_) g.go(c); }
    void fill() {
        for (int i = 0; i < kN; i++) now_.v[i] = g_[i].v;
        now_.kg = keyGlide();
        now_.v[SINGERS] = g_[SINGERS].t; now_.v[SEED] = g_[SEED].t; now_.word = word_; now_.once = once_; now_.wordSec = wordB_ > 0 ? wordB_ * 60 / bpm_ : g_[TRATE].v; now_.pmSt = pmSt_; now_.sr = sr_;
    }
    // the next piece of every line, summed left and right
    void singWords() {
        fill(); const int CT = now_.ct; wPos_ = CMAX - CT; std::memset(wL_, 0, sizeof wL_); std::memset(wR_, 0, sizeof wR_);
        const double *v = now_.v, u = u_ + (double)done_ * bpf_; sung::Knobs K; K.sr = sr_; K.ct = CT; K.cm = v[SIZE]; K.walls = v[WALLS] / 100; K.press = v[PRESS] / 100; K.breath = v[BREATH] / 100; K.rasp = v[RASP] / 100; K.human = std::min(1.0, v[HUMAN] * .016); K.vib = v[VIB] * .016; K.rate = v[VRATE];
        K.tune = mix_[5]; K.hiss = mix_[4]; K.voice = v[VOICE] / 100; K.shift = v[TUNE] + v[FINE] / 100 + now_.pmSt;
        const double hc = std::exp(-dsp::TAU * 85 / sr_); float o[CMAX];
        const double bps = bpf_ * sr_, song = u - turn_;
        auto one = [&](sung::Line& l, Seat& s, double u, int part, float* tone = nullptr) {
            bool more = false;
            if (real_ && part >= 0) {   // a real singer: its finished lines and nothing else. The lead's mouth goes on for the picture
                if (part < (int)drawn()) l.piece(K, u, bps, o, true); else std::memset(o, 0, sizeof(float) * (size_t)CT);
                ready_.piece(part, song, bps, sr_, CT, rolling_, o); more = !ready_.idle(part); if (s.quiet && !more) return;
            } else if (real_) {   // a key by hand: a plain soft tone to find the melody with
                if (l.idle() && s.quiet) return;
                l.piece(K, u, bps, o, true); const double f = 440 * std::exp2((l.pitch() + K.shift - 69) / 12) / sr_; const float to = l.idle() ? 0.f : (float)std::min(.45, l.loud() * 1.2), d = (to - tone[1]) / (float)CT;
                for (int i = 0; i < CT; i++) { tone[0] += (float)f; if (tone[0] >= 1) tone[0] -= 1; tone[1] += d; o[i] = tone[1] * (float)(std::sin(dsp::TAU * tone[0]) + .18 * std::sin(2 * dsp::TAU * tone[0])); }
            } else if (l.idle() && s.quiet && (part < 0 || ready_.idle(part))) { l.piece(K, u, bps, o); if (l.idle()) return; } else l.piece(K, u, bps, o);
            if (!real_ && part >= 0 && !ready_.idle(part)) ready_.piece(part, song, bps, sr_, CT, false, o);   // just switched: it fades
            const sung::Part* p = l.part(); const double d_ = p->away(mix_[6]); const float g = p->gain * p->loudAt(d_) * (float)(p->role == sung::ANSWER ? mix_[1] * mix_[3] : mix_[p->role]), pan = p->pan * (float)(v[WIDTH] / 70), a = (float)dsp::clamp(pan, -1, 1), gl = g * std::sqrt(.5f * (1 - a)) * 1.414f, gr = g * std::sqrt(.5f * (1 + a)) * 1.414f;
            if (s.quiet) { s = Seat(); s.gl = gl; s.gr = gr; } s.quiet = (l.idle() || (real_ && part >= 0)) && !more;
            const double top = std::min(p->topAt(d_), v[CUT]), G = std::tan(dsp::PI * dsp::clamp(top, 60, std::min(20000.0, .42 * sr_)) / sr_), d = 1 / (1 + G * (G + 1.5)); const bool calm = top < 17000; const float dl = (gl - s.gl) / (float)CT, dr = (gr - s.gr) / (float)CT;
            for (int i = 0; i < CT; i++) {
                s.z2 = hc * (s.z2 + o[i] - s.z1); s.z1 = o[i]; double x = s.z2; const double v3 = x - s.s2, v1 = d * (s.s1 + G * v3), v2 = s.s2 + G * v1; s.s1 = 2 * v1 - s.s1; s.s2 = 2 * v2 - s.s2; if (calm) x = v2;
                s.gl += dl; s.gr += dr; wL_[wPos_ + i] += (float)x * s.gl; wR_[wPos_ + i] += (float)x * s.gr;
            }
            s.s1 = dsp::flush(s.s1); s.s2 = dsp::flush(s.s2); s.z2 = dsp::flush(s.z2);
        };
        for (size_t i = 0; i < choir_.parts.size(); i++) one(lines_[i], seat_[i], u, (int)i);
        for (size_t i = 0; i < keys_.size(); i++) one(keys_[i], seat_[lines_.size() + i], hand_ + (double)done_ * bpf_, -1, tone_[i]);
    }
    // for the picture: the newest voice's loudness, the mouth as it stands, the size, the folds' pitch
    void tell(int m) {
        if ((say_ -= m) > 0) return;
        say_ = (long)(sr_ / 40);
        const Voice* b = nullptr; for (const Voice& v : v_) if (v.on && (!b || v.born > b->born)) b = &v;
        if (choir_.any()) {   // the lead, or the key played last
            const sung::Line* l = lines_[0].idle() ? nullptr : &lines_[0]; for (auto& k : keys_) if (!k.idle() && (!l || k.born > l->born)) l = &k;
            if (l) { const float o[kSay] = {(float)l->loud() * 2, l->mouth(0), l->mouth(1), l->mouth(2), l->mouth(3), l->mouth(4), 0, (float)now_.v[SIZE], (float)l->pitch(), l->mouth(6)}; std::memcpy(dr_, o, sizeof o); seq_++; return; }
        }
        if (!b) return;
        const tract::Mouth& w = b->limbs.at;
        const float o[kSay] = {(float)b->heard, (float)w.front, (float)w.open, (float)w.lips, (float)w.tip, (float)w.nose, (float)w.squeeze, (float)b->size, (float)b->note, (float)b->limbs.voice};
        std::memcpy(dr_, o, sizeof o); seq_++;
    }

    Voice v_[NV]; std::array<Glide, kN> g_; Now now_{}; SpaceRoom room_;
    double gain_ = 1, space_ = 0, wet_ = 0, kc_ = .01, pmSt_ = 0, lastNote_ = -1, wordB_ = 0; long say_ = 0; int left_ = 0, nh_ = 0, held_[32] = {};
    struct Seat { double z1 = 0, z2 = 0, s1 = 0, s2 = 0; float gl = 0, gr = 0; bool quiet = true; };   // where a line stands: its low cut, its distance, left and right
    sung::Ready ready_; bool real_ = false; float tone_[sung::Choir::kKeys][2] = {};   // the finished lines of a real singer; the keys' tone: where it is, how loud
    void real(const std::string& vn) { real_ = vn.size() == 16; ready_.take(shelf::idOf(vn)); if (!real_) ready_.stop(); }   // no "vn": the voice made here, the robot effect
    size_t drawn() const { return real_ ? std::min<size_t>(1, choir_.parts.size()) : lines_.size(); }   // whose mouth moves
    sung::Choir choir_; std::array<sung::Line, sung::Choir::kMost> lines_; std::array<sung::Line, sung::Choir::kKeys> keys_; std::array<Seat, sung::Choir::kMost + sung::Choir::kKeys> seat_;
    double air_ = 0, airNow_ = 0, airL_ = 0, airR_ = 0;
    double mix_[7] = {1, 1, 1, 1, 1, 0, 0}, u_ = 0, bpf_ = 1 / 24000.0, turn_ = 0, loopA_ = -1, loopB_ = -1, hand_ = 0;   // hand_: beats that go on when the song stands, for the keys
    long done_ = 0; bool rolling_ = false, placed_ = false; int wPos_ = CMAX; float wL_[CMAX] = {}, wR_[CMAX] = {}; size_t word2_ = 0;
    int word_ = 0; bool once_ = false, mono_ = false; unsigned long age_ = 0; static constexpr int kSay = 10; float dr_[kSay] = {}; uint32_t seq_ = 0;
};

}  // namespace
REGISTER_AL_INSTRUMENT("thrt", ThroatInst);

}  // namespace inst
}  // namespace al
