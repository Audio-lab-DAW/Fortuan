// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Strip (dev_strip.h): Drums is the Drum Bus bit for bit; every dial of Vocal and Master does its own thing and nothing at 0.
#include <chrono>
#include <complex>
#include <cstdio>
#include "../engine/core/dev_strip.h"
using namespace al;
static int good = 0, bad = 0; constexpr double SR = 48000;
static void check(bool ok, const std::string& w, double v = 0) { (ok ? good : bad)++; printf("%s %s (%.4g)\n", ok ? "ok  " : "FAIL", w.c_str(), v); }
using Num = std::vector<std::pair<std::string, double>>; struct St { std::vector<float> L, R; };
static JValue obj(const std::string& job, const Num& n) { JValue o; o.t = JValue::Object; JValue s; s.t = JValue::String; s.s = job; if (!job.empty()) o.o.push_back({"job", s}); for (auto& q : n) { JValue x; x.t = JValue::Number; x.n = q.second; o.o.push_back({q.first, x}); } return o; }
template <class D> static St run(const std::string& job, const Num& n, const St& x, int block = 128, RenderContext* cx = nullptr) {
    static RenderContext c0; RenderContext& c = cx ? *cx : c0; D d(c); d.init(obj(job, n)); d.ready(); St y; y.L.resize(x.L.size()); y.R = y.L;
    for (size_t i = 0; i < x.L.size(); i += block) { const int m = (int)std::min<size_t>(block, x.L.size() - i); d.process(&x.L[i], &x.R[i], &y.L[i], &y.R[i], m); }
    return y;
}
static St go(const std::string& job, const Num& n, const St& x, int block = 128) { return run<strip::Strip>(job, n, x, block); }
static double tone(const std::vector<float>& x, size_t a, size_t n, double f) { std::complex<double> s = 0; double w = 0; for (size_t i = 0; i < n; i++) { const double h = .5 - .5 * std::cos(6.283185307 * i / n); s += h * x[a + i] * std::polar(1., -6.283185307 * f * i / SR); w += h; } return 2 * std::abs(s) / w; }
static double db(double x) { return 20 * std::log10(x + 1e-12); }
static double rms(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return 10 * std::log10(s / (double)(b - a) + 1e-20); }
static double peak(const St& x) { double p = 0; for (size_t i = 0; i < x.L.size(); i++) p = std::max(p, (double)std::max(std::fabs(x.L[i]), std::fabs(x.R[i]))); return p; }
static St sines(const std::vector<std::pair<double, double>>& f, double sec, double other = 1) { St x; for (int i = 0; i < sec * SR; i++) { double l = 0; for (auto& q : f) l += q.second * std::sin(6.283185307 * q.first * i / SR); x.L.push_back((float)l); x.R.push_back((float)(l * other)); } return x; }
int main() {
    uint32_t r = 7; auto rnd = [&] { r = r * 1664525u + 1013904223u; return (int32_t)r / 2147483648.; };
    St drum; for (int i = 0; i < 96000; i++) { const double t = std::fmod(i / SR, .25); drum.L.push_back((float)(.7 * std::exp(-t * 18) * std::sin(400 * std::exp(-t * 30) + 340 * t) + .3 * std::exp(-t * 60) * rnd())); drum.R.push_back((float)(drum.L.back() * .8 + .05 * rnd() * std::exp(-t * 40))); }
    const Num bus{{"drive", 45}, {"crunch", 30}, {"trans", 40}, {"boom", 50}, {"freq", 55}, {"decay", 60}, {"damp", 9000}, {"mix", 80}, {"out", -2}};
    { const St a = run<gdb::Bus>("", bus, drum), b = go("drums", bus, drum), c = go("", bus, drum); bool same = a.L == b.L && a.R == b.R && a.L == c.L; check(same, "Drums and an old song's Drum Bus: bit for bit the Drum Bus"); }
    { const St y = go("vocal", {}, drum); check(y.L == drum.L && y.R == drum.R, "Vocal with every dial at 0 changes nothing"); }
    { RenderContext c; strip::Strip d(c); d.init(obj("master", {})); d.ready(); const int late = d.lookAhead(); const St y = go("master", {}, drum); double m = 0; for (size_t i = (size_t)late; i < y.L.size(); i++) m = std::max(m, (double)std::fabs(y.L[i] - drum.L[i - late])); check(m < 1e-6 && late > 0 && late < 480, "Master with every dial at 0 is only late", m); }
    for (const char* job : {"vocal", "master"}) {
        Num all; for (const char* k : strip::Strip::kKey[strip::Strip::jobOf(job)]) all.push_back({k, 60});
        const St a = go(job, all, drum); for (int b : {17, 480}) { const St y = go(job, all, drum, b); double m = 0; for (size_t i = 0; i < y.L.size(); i++) m = std::max(m, (double)std::fabs(y.L[i] - a.L[i])); check(m < 1e-6, std::string(job) + " the same in blocks of " + std::to_string(b), m); }
        for (auto& q : all) q.second = 100; St loud = drum; for (auto* v : {&loud.L, &loud.R}) for (float& s : *v) s *= 3; const St y = go(job, all, loud); bool fin = true; for (float s : y.L) fin &= std::isfinite(s); check(fin && peak(y) < 20, std::string(job) + " all dials up, three times too loud", peak(y));
        St z = drum; z.L.resize(96000 * 4); z.R.resize(96000 * 4); const St q = go(job, all, z); check(rms(q.L, 330000, 384000) < -140, std::string(job) + " falls silent", rms(q.L, 330000, 384000));
        RenderContext c; strip::Strip d(c); d.init(obj(job, all)); d.ready(); std::vector<float> o(128), o2(128); const auto t = std::chrono::steady_clock::now(); for (int k = 0; k < 40; k++) for (size_t i = 0; i + 128 <= drum.L.size(); i += 128) d.process(&drum.L[i], &drum.R[i], o.data(), o2.data(), 128); const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 80 * 100; check(s < 4, std::string(job) + " percent of a core, all six", s);
        // turned while it sounds: no click
        const St hum = sines({{200, .25}}, 1); for (const char* k : strip::Strip::kKey[strip::Strip::jobOf(job)]) { RenderContext cc; strip::Strip e(cc); e.init(obj(job, {{k, 0}})); e.ready(); St y = hum; const int ix = e.numIdx(k); for (size_t i = 0; i < hum.L.size(); i += 128) { if (i == 24064) e.setNum(ix, 100); e.process(&hum.L[i], &hum.R[i], &y.L[i], &y.R[i], (int)std::min<size_t>(128, hum.L.size() - i)); } double j = 0, was = 0; for (size_t i = 12000; i < 47000; i++) { const double dd = std::fabs(y.L[i] - 2 * y.L[i - 1] + y.L[i - 2]); (i < 23900 ? was : j) = std::max(i < 23900 ? was : j, dd); } check(j < .02, std::string(job) + " " + k + " turned at once: no click", j); }
    }
    // Vocal: words of a buzz with an s in them, a hum between them
    St v; const int word = 24000; for (int i = 0; i < 6 * word; i++) { const double t = i % word / SR; double x = .0015 * std::sin(6.283185307 * 50 * i / SR) + .0012 * rnd(); static double hp = 0, pn = 0; const double n = rnd(); hp = n - pn; pn = n; const double lv = i / word % 2 ? .1 : .4; if (t < .2) for (int k = 1; k < 20; k++) x += lv * .5 / k * std::sin(6.283185307 * 150 * k * i / SR); else if (t < .28) x += lv * .5 * hp; v.L.push_back((float)x); } v.R = v.L;
    const auto seg = [&](const St& y, int w, double a, double b) { return rms(y.L, (size_t)(w * word + a * SR), (size_t)(w * word + b * SR)); };
    { const St y = go("vocal", {{"clean", 100}}, v); check(seg(v, 2, .42, .49) - seg(y, 2, .42, .49) > 6 && std::fabs(seg(v, 2, .05, .18) - seg(y, 2, .05, .18)) < 1.5, "Clean: quieter between the words, the words stay", seg(v, 2, .42, .49) - seg(y, 2, .42, .49)); }
    { const St y = go("vocal", {{"ess", 80}}, v); const double s = seg(v, 2, .21, .27) - seg(y, 2, .21, .27), s2 = seg(v, 3, .21, .27) - seg(y, 3, .21, .27); check(s > 5 && std::fabs(s - s2) < 2 && std::fabs(seg(v, 2, .05, .18) - seg(y, 2, .05, .18)) < .6, "S: the s softer, loud or quiet, the rest stays", s); }
    { const St y = go("vocal", {{"even", 80}}, v); const double was = seg(v, 2, .05, .18) - seg(v, 3, .05, .18), is = seg(y, 2, .05, .18) - seg(y, 3, .05, .18); check(was - is > 4, "Even: loud and quiet words closer, dB", was - is); check(std::fabs(rms(y.L, 0, y.L.size()) - rms(v.L, 0, v.L.size())) < 4.5, "Even: about as loud", rms(y.L, 0, y.L.size()) - rms(v.L, 0, v.L.size())); }
    const St two = sines({{50, .1}, {220, .1}, {900, .1}, {15000, .1}}, 1);
    const auto at = [&](const St& y, double f) { return db(tone(y.L, 24000, 20000, f) / .1); };
    { const St y = go("vocal", {{"body", 100}}, two); check(at(y, 220) > 5 && std::fabs(at(y, 15000)) < .3, "Body lifts 220 Hz", at(y, 220)); }
    { const St y = go("vocal", {{"air", 100}}, two); check(at(y, 15000) > 7 && std::fabs(at(y, 220)) < .3, "Air lifts the top", at(y, 15000)); }
    { St x = v; x.L.resize(6 * word + 48000); x.R = x.L; const St y = go("vocal", {{"room", 60}}, x); check(rms(y.L, 5 * word + 14400, 5 * word + 20000) > -55 && rms(y.L, 5 * word + 14400, 5 * word + 20000) > rms(x.L, 5 * word + 14400, 5 * word + 20000) + 3, "Space rings on", rms(y.L, 5 * word + 14400, 5 * word + 20000)); }
    // Master
    const St wide = sines({{50, .1}, {1000, .1}}, 1, .2);
    const auto spread = [&](const St& y, double f) { St s; for (size_t i = 0; i < y.L.size(); i++) s.L.push_back((y.L[i] - y.R[i]) / 2); return db(tone(s.L, 24000, 20000, f) / .04); };
    { const St y = go("master", {{"low", 100}}, wide); check(spread(y, 50) < -10 && std::fabs(spread(y, 1000)) < .5, "Low: the lows stand in the middle", spread(y, 50)); }
    { const St y = go("master", {{"tilt", 100}}, two); check(at(y, 50) < -3 && at(y, 15000) > 3, "Tilt: brighter", at(y, 15000)); const St z = go("master", {{"tilt", -100}}, two); check(at(z, 50) > 3 && at(z, 15000) < -3, "Tilt: darker", at(z, 50)); }
    { const St y = go("master", {{"glue", 100}}, v); const double was = seg(v, 2, .05, .18) - seg(v, 3, .05, .18), is = seg(y, 2, .05, .18) - seg(y, 3, .05, .18); check(was - is > 1, "Glue: closer, dB", was - is); }
    { const St s = sines({{1000, .3}}, 1); const St y = go("master", {{"warm", 100}}, s); const double h2 = db(tone(y.L, 24000, 20000, 2000) / .3), h1 = db(tone(y.L, 24000, 20000, 1000) / .3); check(h2 > -45 && h2 < -15 && std::fabs(h1) < 2, "Warm: a second overtone, as loud", h2);
      const St hi = sines({{9100, .8}}, 1); const St q = go("master", {{"warm", 100}}, hi); check(db(tone(q.L, 24000, 20000, 48000 - 5 * 9100.)) < -55 && db(tone(q.L, 24000, 20000, 48000 - 4 * 9100.)) < -44, "Warm: few mirror tones", db(tone(q.L, 24000, 20000, 48000 - 4 * 9100.))); }
    { const St y = go("master", {{"wide", 100}}, wide); check(spread(y, 1000) > 4 && std::fabs(spread(y, 50)) < .8, "Wide: the sides up, the lows stay", spread(y, 1000)); }
    { const St y = go("master", {{"loud", 100}}, drum); check(rms(y.L, 0, 96000) - rms(drum.L, 0, 96000) > 3.5 && peak(y) < .892, "Loud: louder, never over -1 dB", rms(y.L, 0, 96000) - rms(drum.L, 0, 96000)); }
    printf("%d of %d passed\n", good, good + bad); return bad != 0;
}
