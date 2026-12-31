// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Catch ('catch', 30 Dec 2026): it hears which notes are played in a sound, chords too, and plays them with another sound that
// follows how each one is played: its loudness, its bends, its vibrato. For a guitar, a voice, a piano, a synth, a whole loop.
//
//   The ear      instruments/catch_ear.h: up to eight notes at a time, 200 looks a second, on a network of our own.
//   The notes    into the key when asked, octaves, a glide from one to the next, one or two harmony notes in key, a sub under the
//                lowest. Hold keeps them ringing until the next ones are struck.
//   The sound    every note is one wave that is worked out from its overtones and laid anew while it sounds: sound A, sound B or
//                anything in between (Blend), as bright as asked. Nothing folds back, at any pitch. "Its own" takes the overtones
//                that were heard in the note itself, so harmony and octaves sound like the instrument that plays.
//   Its loudness that of the note it came from, weighed by how loud the ear finds each overtone; Follow says how closely it goes on
//                following it after the strike.
//   Touch        lets the pluck, the breath or the hammer of the original through, at once, so the wait for the note is covered.
//   Plays        Its own sound, or the instrument of another track (note_send.h): then only the original comes through here.
//                The same notes go to a MIDI output when one is picked. Faintest: notes under that loudness are not played.
//   Timing       Live: a note starts about 15 to 20 ms after it was struck, nothing else is late. In time: for a recorded clip; the
//                device looks 40 ms ahead (the delay compensation moves everything back), hears better and starts on the hit.
#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "../../dsp/al_fft.h"
#include "../../dsp/al_smooth.h"
#include "../../instruments/catch_ear.h"
#include "../../instruments/catch_tell.h"
#include "catch_sounds.h"
#include "device.h"
#include "song_notes.h"

namespace al {
namespace catchn {

constexpr int kVoices = 24, kWave = 2048;

struct Catch : Processor {
    RenderContext& c; double sr;
    ear::Ear ear; ear::Down down; float hopIn[ear::kHop] = {}; int hopN = 0;
    struct Voice {
        bool on = false, alive = false, held = false; int slot = -1, kind = 0; uint32_t id = 0; long wait = 0;
        int heard = 0; double shift = 0;                      // the key it was heard on, semitones from there to what it plays
        double bend = 0, pitch = 0, to = 0;                   // to: where the pitch goes
        double strike = 0, level = 0, amp = 0, env = 0, born = 0; float over[ear::kOver] = {};
        double ph[3] = {0, 0, 0}; std::vector<float> wave[2]; int now = 0; double cross = 1; double keyF = -1, keyL = -1, keyA = -1; int keyG = -1; bool drawn = false;
        float peak = 0;
        uint32_t life = 0, sentLife = 0; int sent = -1;       // the key it has sent elsewhere, and for which note of its own
    } v[kVoices];
    // Plays another track, or a MIDI output
    NoteSend send; char toId[48] = "", port[96] = ""; uint8_t pressed[128] = {}; int sounding = 0; uint32_t struckN = 0; float bent = 0; double floorAt = 0;
    uint32_t waiting[ear::kMost] = {};                        // struck under Faintest: played if it grows over it
    dsp::RealFft<float> fft{kWave}; std::vector<std::complex<float>> X; std::vector<float> amps; std::vector<std::complex<float>> turn;
    std::vector<float> dl, dr; size_t at = 0; int late = 0;    // the original, waiting for "In time"
    dsp::Smoother mix, touch, width, sub, wetIn; double fast = 0, slow = 0, open = 0, subPh = 0, subHz = 60, subAmp = 0;
    double hpM = 0, last = 60; bool some = false; long samples = 0;
    // settings
    int snd[2] = {Warm, Strings}, up2 = 0, oct = 0, harm = 0, gen = 0; double blend = 0, bright = 50, attack = 5, release = 300, follow = 1, glide = 0, bends = 1, hlev = .7, subLev = 0; bool snap = false, hold = false, clip = false;
    SongNotes notes; bool first = true;
    static constexpr int kSays = 4 + 6 * ear::kMost; std::array<std::atomic<float>, kSays> says{}; std::atomic<uint32_t> said{0}; float inPeak = 0, wetPeak = 0;

    explicit Catch(RenderContext& cx) : c(cx), sr(cx.sampleRate) {
        ear.make(); down.make(sr); X.assign(kWave / 2 + 1, {}); amps.assign(kWave / 4 + 1, 0.f); turn.resize(kWave / 4 + 1);
        for (int h = 0; h <= kWave / 4; h++) { const double a = -M_PI / 2 - .31 * h * (h - 1.0) / (1 + .02 * h); turn[(size_t)h] = {(float)std::cos(a), (float)std::sin(a)}; }   // one set of phases for all sounds, so that a blend never cancels
        for (auto& q : v) for (auto& w : q.wave) w.assign(kWave + 3, 0.f);
        dl.assign((size_t)(.04 * sr) + 1, 0.f); dr = dl;
        for (auto* s : {&mix, &touch, &sub}) s->setTime(12, sr);
        width.setTime(40, sr); wetIn.setTime(8, sr);
    }
    // ---- settings
    void read() {
        auto num = [&](const char* k, double d, double lo, double hi) { const double x = p.nnNum(k, d); return std::isfinite(x) ? std::clamp(x, lo, hi) : d; };
        snd[0] = soundOf(p.orStr("snd", "warm")); snd[1] = soundOf(p.orStr("snd2", "strings")); up2 = (int)std::lround(std::clamp(std::atof(p.orStr("up2", "0").c_str()), 0.0, 2.0));
        blend = num("blend", 0, 0, 100) / 100; bright = num("bright", 50, 0, 100); attack = num("attack", 5, 1, 2000) * .001; release = num("release", 300, 20, 10000) * .001; follow = num("follow", 100, 0, 100) / 100;
        glide = num("glide", 0, 0, 1000) * .001; bends = num("bend", 100, 0, 100) / 100; oct = (int)std::lround(num("oct", 0, -3, 3)); hlev = num("hlev", 70, 0, 100) / 100;
        const std::string h = p.orStr("harm", "off"); harm = h == "3" ? 1 : h == "5" ? 2 : h == "35" ? 3 : h == "3dn" ? 4 : h == "8" ? 5 : h == "8dn" ? 6 : 0;
        snap = p.truthy("snap"); hold = p.truthy("hold"); const bool in = p.is("time", "clip"); if (in != clip) { clip = in; std::fill(dl.begin(), dl.end(), 0.f); std::fill(dr.begin(), dr.end(), 0.f); at = 0; }
        late = clip ? (int)(.04 * sr) : 0;
        const double s = num("sens", 50, 0, 100); ear.gate = std::pow(10, (-34 - .4 * s) / 20); ear.thr = std::exp2((50 - s) / 50); ear.sound = std::clamp(.5 + (50 - s) * .006, .1, .92);
        mix.set(num("mix", 100, 0, 100) / 100); touch.set(num("touch", 30, 0, 100) / 100); width.set(num("width", 40, 0, 100) / 100); sub.set(num("sub", 0, 0, 100) / 100);
        notes.read(p); gen++;
        const double fl = num("floor", 0, 0, 100); floorAt = fl > 0 ? std::pow(10, (-60 + .5 * fl) / 20) : 0;
        const std::string tt = p.orStr("playT", ""), mo = p.orStr("mo", "");
        if (tt != toId || mo != port) { letGo(); std::snprintf(toId, sizeof toId, "%s", tt.c_str()); std::snprintf(port, sizeof port, "%s", mo.c_str()); send.to.store(NoteSend::key(toId), std::memory_order_relaxed); }
        if (first) for (auto* q : {&mix, &touch, &width, &sub}) q->snap(q->target);
    }
    static float sane(float x) { return std::fabs(x) < 1e4f ? x : 0.f; }                        // one bad number must not stay in the ear
    void ready() override { read(); first = false; }
    void set(const JValue& np) override { Processor::set(np); read(); }
    int lookAhead() const override { return late; }
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return sounding ? 1e7 : 3; }      // a note held elsewhere must still get its end
    NoteSend* noteSend() override { return &send; }
    ~Catch() override {                                       // taken out while a note sounds elsewhere: its end is still told
        if (!toldAny) return;
        for (int k = 0; k < 128; k++) if (pressed[k]) say(NoteSend::Off, k, 0.f);
    }
    void flushTiny() override {}
    double beatNow() const { const double b = double(c.bpm) > 1 ? double(c.bpm) : 120; return double(c.beat0) + (winStart + winOff) * b / 60 / sr; }

    // ---- the notes elsewhere
    bool sends() const { return toId[0] || port[0]; }
    bool toldAny = false;
    void say(uint8_t kind, int pitch, float val) {            // to the app
        toldAny = true;
        catchn::Told e; std::memcpy(e.to, toId, sizeof e.to); std::memcpy(e.port, port, sizeof e.port); e.serial = send.serial; e.kind = kind; e.pitch = (uint8_t)pitch; e.v = val; tell(e);
    }
    void emit(uint8_t kind, int pitch, float val) {
        if (toId[0] && !send.lost.load(std::memory_order_relaxed)) send.push({kind, (uint8_t)pitch, val});
        if (!c.taps) return;                                  // an export's notes go to no MIDI output and no recording
        say(kind, pitch, val);
    }
    void lift(Voice& q) { if (q.sent < 0) return; if (pressed[q.sent] && !--pressed[q.sent]) { sounding--; emit(NoteSend::Off, q.sent, 0.f); } q.sent = -1; }
    void letGo() { for (auto& q : v) lift(q); if (bent != 0) { bent = 0; emit(NoteSend::Bend, 0, 0.f); } }
    void pass() {                                             // after each look: what started and what ended
        if (!sends()) return;
        auto sounds = [](const Voice& q) { return q.on && (q.alive || q.held) && q.wait <= 0; };
        auto keyOf = [](const Voice& q) { return std::clamp((int)std::lround(q.heard + q.shift), 0, 127); };
        int active = 0; for (auto& q : v) active += sounds(q);
        for (auto& q : v) if (q.sent >= 0 && (!sounds(q) || q.sentLife != q.life || (active > 1 && keyOf(q) != q.sent))) lift(q);
        for (auto& q : v) if (sounds(q) && q.sent < 0) {
            const int k = keyOf(q); const double loud = std::clamp(1 + std::log10(std::max(1e-5, q.level) / .5) / 1.8, .05, 1.0);
            if (pressed[k]) emit(NoteSend::Off, k, 0.f); else sounding++;      // struck again
            pressed[k]++; emit(NoteSend::On, k, (float)(q.kind ? loud * std::max(.02, hlev) : loud)); q.sent = k; q.sentLife = q.life;
        }
        float b = 0;                                          // a bend can only be told while one note sounds
        if (sounding == 1) for (auto& q : v) if (q.sent >= 0) b = (float)(q.heard + q.shift + q.bend * bends - q.sent);
        if (std::fabs(b - bent) > .04f || (b == 0 && bent != 0)) { bent = b; emit(NoteSend::Bend, 0, b); }
    }

    // ---- notes
    uint16_t mask = 0xFFF;
    int target(int heard) const { return (snap ? SongNotes::snap(heard, mask) : heard) + 12 * oct; }
    bool companion(int kind, int q, int& to) const {           // the harmony notes of q
        if (kind == 0) { to = q; return true; }
        const bool key = mask != 0xFFF; auto above = [&](int steps, int plain) { return key ? SongNotes::walk(q, steps, mask) : q + plain; };
        switch (harm) {
            case 1: to = above(2, 4); return kind == 1;
            case 2: to = above(4, 7); return kind == 1;
            case 3: to = kind == 1 ? above(2, 4) : above(4, 7); return true;
            case 4: to = above(-2, -3); return kind == 1;
            case 5: to = q + 12; return kind == 1;
            case 6: to = q - 12; return kind == 1;
            default: return false;
        }
    }
    void place(Voice& q) {                                     // where its pitch goes, from what is heard now
        const int main = target(q.heard); int to = main; if (!companion(q.kind, main, to)) to = main;
        q.shift = to - q.heard; q.to = q.heard + q.shift + q.bend * bends;
    }
    void begin(const ear::Strike& s) {
        const ear::Heard& n = ear.note[s.slot];
        bool any = false; for (auto& q : v) any |= q.on && q.alive;
        if (hold && !any) for (auto& q : v) if (q.held) q.held = false;                            // the next chord: the last one goes
        long wait = 0; if (clip && s.late) wait = std::max(0L, (long)(late - (s.late + 1) * ear::kHop * sr / ear::kRate - down.late()));
        for (auto& q : v) if (q.on && q.alive && (q.slot == s.slot)) { q.alive = false; q.held = false; }     // struck again: the old one lets go
        double from = last; if (some) for (auto& q : v) if (q.on && q.kind == 0) from = q.pitch;
        for (int kind = 0; kind < 3; kind++) {
            const int main = target(n.note); int to; if (!companion(kind, main, to)) continue;
            if (to < 5 || to > 125) continue;
            Voice* b = nullptr; for (auto& q : v) if (!q.on) { b = &q; break; }
            if (!b) { b = &v[0]; for (auto& q : v) if (q.amp * q.env < b->amp * b->env) b = &q; }
            Voice& q = *b; q.on = q.alive = true; q.held = false; q.slot = s.slot; q.kind = kind; q.id = n.id; q.wait = wait; q.heard = n.note; q.bend = n.bend; place(q);
            q.pitch = glide > .001 && some ? from + (to - main) : q.to; q.strike = q.level = n.level; q.amp = 0; q.env = 0; q.born = 0; q.cross = 1; q.drawn = false; q.keyF = -1; q.peak = 0;
            std::memcpy(q.over, n.over, sizeof q.over); q.ph[0] = 0; q.ph[1] = .37; q.ph[2] = .71; q.life = ++struckN;
        }
        last = target(n.note); some = true;
    }
    void look() {                                              // 200 times a second
        ear.step(hopIn); mask = notes.at(beatNow());
        for (auto& q : v) if (q.on && q.alive) {
            const ear::Heard& n = ear.note[q.slot];
            if (!n.on || n.id != q.id) { q.alive = false; q.held = hold; continue; }
            q.heard = n.note; q.bend = n.bend; place(q); q.level = n.level; if (n.age < 22) q.strike += (n.level - q.strike) * .25; std::memcpy(q.over, n.over, sizeof q.over);
        }
        for (int i = 0; i < ear.strikes; i++) {
            const ear::Strike& s = ear.strike[i];
            if (ear.note[s.slot].level >= floorAt) { waiting[s.slot] = 0; begin(s); } else waiting[s.slot] = ear.note[s.slot].id;
        }
        for (int i = 0; i < ear::kMost; i++) if (waiting[i]) {
            const ear::Heard& n = ear.note[i];
            if (!n.on || n.id != waiting[i] || n.age > 60) waiting[i] = 0;
            else if (n.level >= floorAt) { waiting[i] = 0; begin({i, 0}); }
        }
        if (!hold) for (auto& q : v) q.held = false;
        pass();
        report();
    }

    // ---- sound
    void draw(Voice& q) {                                      // its wave, from its overtones
        const double f0 = SongNotes::hz(q.pitch), loud = std::clamp(1 + std::log10(std::max(1e-5, q.level) / .5) / 1.8, 0.0, 1.0); const bool live = (blend < 1 && lives(snd[0])) || (blend > 0 && lives(snd[1]));
        const double kF = std::round(q.pitch * 3), kL = live ? std::round(loud * 24) : 0, kA = live ? std::floor(4 * std::log2(1 + q.born * 40)) : 0;
        const bool own = (blend < 1 && snd[0] == Own) || (blend > 0 && snd[1] == Own);
        if (q.drawn && kF == q.keyF && kL == q.keyL && kA == q.keyA && gen == q.keyG && !(own && q.alive)) return;
        q.keyF = kF; q.keyL = kL; q.keyA = kA; q.keyG = gen;
        const int most = std::clamp((int)(std::min(.44 * sr, 18000.0) / f0), 1, kWave / 4); std::fill(amps.begin(), amps.end(), 0.f);
        const double tilt = (bright - 50) / 50; double w = 0, ref = 0;
        for (int s = 0; s < 2; s++) {
            const double g = s ? blend : 1 - blend; if (g <= 0) continue;
            const int step = s ? 1 << up2 : 1; double e = 1e-12;
            for (int h = 1; h * step <= most; h++) { const double a = overtone(snd[s], h, f0 * step * h, loud, q.born, q.over); e += a * a * earWeight(f0 * step * h); }
            const double k = g / std::sqrt(e);
            for (int h = 1; h * step <= most; h++) amps[(size_t)(h * step)] += (float)(k * overtone(snd[s], h, f0 * step * h, loud, q.born, q.over));
        }
        for (int h = 1; h <= most; h++) {                      // Brightness: a tilt around the note and a soft lid
            const double f = f0 * h, t = tilt >= 0 ? std::pow(std::min(f / f0, 24.0), .7 * tilt) : std::pow((double)h, 1.6 * tilt) / (1 + std::pow(f / (9000 * std::exp2(5 * tilt)), 4)) ;
            amps[(size_t)h] *= (float)t; w += (double)amps[(size_t)h] * amps[(size_t)h] * earWeight(f);
        }
        const double fh = SongNotes::hz(q.heard); for (int h = 1; h <= ear::kOver; h++) ref += (double)q.over[h - 1] * q.over[h - 1] * earWeight(fh * h);
        const double g = std::clamp(std::sqrt(ref / std::max(w, 1e-12)), .05, 3.0);                    // as loud as the note it came from
        X[0] = 0; X[kWave / 2] = 0; for (int h = 1; h < kWave / 2; h++) X[(size_t)h] = h <= most ? turn[(size_t)h] * (float)(amps[(size_t)h] * g * kWave / 2) : std::complex<float>{};
        const int to = q.drawn ? 1 - q.now : q.now; auto& t = q.wave[to]; fft.inverse(X.data(), t.data()); t[kWave] = t[0]; t[kWave + 1] = t[1]; t[kWave + 2] = t[2];
        if (q.drawn) { q.now = to; q.cross = 0; } q.drawn = true;
    }
    static float tap(const std::vector<float>& t, double ph) {
        const double x = ph * kWave; const int i = (int)x; const float f = (float)(x - i), a = t[(size_t)i], b = t[(size_t)i + 1], y0 = t[(size_t)(i ? i - 1 : kWave - 1)], y3 = t[(size_t)i + 2];
        const float c1 = .5f * (b - y0), c2 = y0 - 2.5f * a + 2 * b - .5f * y3, c3 = .5f * (y3 - y0) + 1.5f * (a - b); return ((c3 * f + c2) * f + c1) * f + a;
    }
    void sing(Voice& q, float* L, float* R, int n) {
        int i = 0; if (q.wait > 0) { i = (int)std::min<long>(q.wait, n); q.wait -= i; if (i >= n) return; }
        const double atk = 1 - std::exp(-32 / (std::max(.0007, attack / 3) * sr)), rel = std::exp(-32 / (release / 4.6 * sr)), soft = 1 - std::exp(-32 / (.007 * sr)), gl = glide > .001 ? 1 - std::exp(-32 / (glide / 3 * sr)) : 1 - std::exp(-32 / (.004 * sr));
        float top = 0;
        while (i < n) {
            const int m = std::min(32, n - i); if (q.cross >= 1) draw(q);
            const double part = m / 32.0, want = q.strike > 0 ? q.strike * std::pow(std::clamp(q.level / q.strike, 1e-4, 4.0), follow) : 0;
            const double a0 = q.amp * q.env; if (q.amp <= 0) q.amp = want; q.amp += (want - q.amp) * soft * part;
            if (q.alive || q.held) q.env += (1.001 - q.env) * atk * part; else q.env *= part == 1 ? rel : std::pow(rel, part);
            q.env = std::min(q.env, 1.0); q.pitch += (q.to - q.pitch) * std::min(1.0, gl * part);
            const double a1 = q.amp * q.env, inc = SongNotes::hz(q.pitch) / sr; q.born += m / sr;
            const double W = wNow + (wEnd - wNow) * i / n, up = std::exp2(W * 9 / 1200), d[3] = {inc, inc * up, inc / up}; const float dMid = (midEnd - midNow) / n, dSide = (sideEnd - sideNow) / n; float mid = midNow + dMid * i, side = sideNow + dSide * i;
            const double k0 = q.kind ? hlNow : evNow, k1 = q.kind ? hlEnd : evEnd, kg = k0 + (k1 - k0) * i / n, dkg = (k1 - k0) / n; const double cx = 1 / (.011 * sr);
            const auto &t = q.wave[q.now], &o = q.wave[1 - q.now];
            for (int j = 0; j < m; j++) {
                mid += dMid; side += dSide; const float g = (float)((kg + dkg * j) * (a0 + (a1 - a0) * (j + 1) / m)); float s[3]; const int heads = std::max(wNow, wEnd) > .001 ? 3 : 1; s[1] = s[2] = 0;
                if (q.cross < 1) { const float x = (float)q.cross; for (int k = 0; k < heads; k++) { const float b = tap(o, q.ph[k]); s[k] = b + (tap(t, q.ph[k]) - b) * x; } q.cross = std::min(1.0, q.cross + cx); }
                else for (int k = 0; k < heads; k++) s[k] = tap(t, q.ph[k]);
                for (int k = 0; k < heads; k++) { q.ph[k] += d[k]; if (q.ph[k] >= 1) q.ph[k] -= std::floor(q.ph[k]); }
                const float c0 = s[0] * mid, l = (c0 + s[1] * side) * g, r = (c0 + s[2] * side) * g; L[i + j] += l; R[i + j] += r; top = std::max(top, std::fabs(l));
            }
            i += m;
            if (!q.alive && !q.held && a1 < 2e-6) { q.on = false; break; }
        }
        q.peak = std::max(top, q.peak * .8f);
    }
    std::vector<float> wl = std::vector<float>(256), wr = std::vector<float>(256);
    double wNow = 0, wEnd = 0, hlNow = .7, hlEnd = .7, evNow = 1, evEnd = 1; float midNow = 1, midEnd = 1, sideNow = 0, sideEnd = 0;   // Width and the harmony's level, from the start to the end of this piece
    void render(int n) {
        wNow = wEnd; midNow = midEnd; sideNow = sideEnd; hlNow = hlEnd; evNow = evEnd; for (int i = 0; i < n; i++) wEnd = width.tick();
        const double soon = 1 - std::exp(-n / (.012 * sr)), even = std::pow(1 + (harm == 0 ? 0 : harm == 3 ? 2 : 1) * hlev * hlev, -.4);   // as loud with harmony as without
        evEnd += (even - evEnd) * soon; hlEnd += (hlev * even - hlEnd) * soon; midEnd = (float)std::sqrt(std::max(.2, 1 - .8 * wEnd)); sideEnd = (float)(.62 * std::sqrt(wEnd));
        std::fill(wl.begin(), wl.begin() + n, 0.f); std::fill(wr.begin(), wr.begin() + n, 0.f);
        const Voice* low = nullptr; for (auto& q : v) if (q.on) { sing(q, wl.data(), wr.data(), n); if (q.on && q.kind == 0 && q.wait <= 0 && (q.alive || q.held) && (!low || q.to < low->to)) low = &q; }
        if (sub.target > 0 || sub.v > 1e-5 || subAmp > 1e-6) {      // one octave under the lowest note, never under 30 Hz
            double want = 0; if (low) { double f = SongNotes::hz(low->pitch) / 2; while (f < 30) f *= 2; while (f > 110) f /= 2; subHz += (f - subHz) * (subAmp < 1e-4 ? 1 : std::min(1.0, n / (.012 * sr))); want = low->amp * 1.3; }
            const double k = 1 - std::exp(-1 / ((want > subAmp ? .006 : .06) * sr));
            for (int i = 0; i < n; i++) { subAmp += (want - subAmp) * k; subPh += subHz / sr; if (subPh >= 1) subPh -= 1; const float s = (float)(subAmp * sub.tick() * std::sin(2 * M_PI * subPh)); wl[(size_t)i] += s; wr[(size_t)i] += s; }
        }
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (first) { read(); first = false; }
        const double fu = 1 - std::exp(-1 / (.0005 * sr)), fd = 1 - std::exp(-1 / (.012 * sr)), su = 1 - std::exp(-1 / (.02 * sr)), sd = 1 - std::exp(-1 / (.07 * sr)), gd = 1 - std::exp(-1 / (.018 * sr));
        int done = 0;
        while (done < n) {
            int m = 0; bool full = false; float y;                  // as far as the next look
            while (done + m < n && m < 256 && !full) { const float x = sane(.5f * (L[done + m] + R[done + m])); inPeak = std::max(inPeak, std::fabs(x)); m++; if (down.push(x, y)) { hopIn[hopN++] = y; full = hopN == ear::kHop; } }
            render(m);
            for (int i = 0; i < m; i++) {
                float l = sane(L[done + i]), r = sane(R[done + i]); if (late) { std::swap(l, dl[at]); std::swap(r, dr[at]); if (++at >= (size_t)late) at = 0; }
                const double a = .5 * std::fabs((double)l + r); fast += (a - fast) * (a > fast ? fu : fd); slow += (a - slow) * (a > slow ? su : sd);
                const double hit = std::clamp((fast / (slow + 1e-5) - 1.4) / 1.6, 0.0, 1.0); open += (hit - open) * (hit > open ? fu : gd);
                const double x = mix.tick(), t = touch.tick(), dry = std::cos(x * M_PI / 2), wet = std::sin(x * M_PI / 2), keep = dry < 1e-9 ? 0 : dry;
                const bool away = toId[0] != 0 && !send.lost.load(std::memory_order_relaxed);              // another instrument plays: nothing of its own here
                const float g = (float)(keep + (1 - keep) * open * (away ? 0 : t) * std::min(1.0, 4 * wet)); const float a1 = away ? 0.f : wl[(size_t)i], b1 = away ? 0.f : wr[(size_t)i]; wetPeak = std::max(wetPeak, std::fabs(a1));
                oL[done + i] = (float)(l * g + a1 * wet); oR[done + i] = (float)(r * g + b1 * wet);
            }
            done += m; if (full) { hopN = 0; look(); }
        }
    }
    // for the picture: the loudness that goes in and comes out, how many notes, then for each note its number (0: none), the pitch
    // that is heard, what is played for it, its loudness, and its harmony notes (0: none)
    void report() {
        if (++samples % 3) return;
        auto put = [&](int i, double x) { says[(size_t)i].store((float)x, std::memory_order_relaxed); }; put(0, inPeak); put(1, wetPeak); inPeak = wetPeak = 0; int n = 0;
        for (int i = 0; i < ear::kMost; i++) {
            const ear::Heard& h = ear.note[i]; double play = 0, a = 0, b = 0, lv = 0; for (auto& q : v) if (h.on && q.on && q.alive && q.slot == i) { (q.kind == 0 ? play : q.kind == 1 ? a : b) = q.pitch; if (q.kind == 0) lv = q.amp * q.env; }
            n += h.on; put(4 + 6 * i, h.on ? 1 + h.id % 1000000 : 0); put(5 + 6 * i, h.on ? h.note + h.bend : 0); put(6 + 6 * i, play); put(7 + 6 * i, h.on ? std::max((double)h.level, lv) : 0); put(8 + 6 * i, a); put(9 + 6 * i, b);
        }
        int ring = 0; for (auto& q : v) ring += q.on && !q.alive; put(2, n); put(3, ring); said.fetch_add(1, std::memory_order_release);
    }
    int drRead(float* o, uint32_t& seq) const override { seq = said.load(std::memory_order_acquire); for (int i = 0; i < kSays; i++) o[i] = says[(size_t)i].load(std::memory_order_relaxed); return kSays; }
};

}  // namespace catchn
}  // namespace al
