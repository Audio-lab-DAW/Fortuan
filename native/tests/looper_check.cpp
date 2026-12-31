// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Looper (dev_looper.h): records, plays exactly what came in, layers, undo, speeds, in time with the song, goes on in a device made
// anew, and never clicks.   build/allooprcheck
#include "../engine/core/dev_looper.h"
#include "../engine/core/json_value.h"
#include <chrono>
#include <cstdio>
#include <functional>
using namespace al;
using Buf = std::vector<float>;
static const double SR = 48000;
static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) { total++; if (!ok) fails++; printf("%s %-78s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v); }
static JValue jv(const std::string& s) { JValue v; std::string e; if (!parseJson(s, v, e)) { printf("bad json %s\n", s.c_str()); exit(2); } return v; }
struct Rig {   // a song at 120: a beat is 24000 frames
    RenderContext c; std::unique_ptr<loopr::Looper> d; std::string id; double t = 0; Buf L, R; int block = 128;
    double v[4] = {0, 0, 0, 0}, src = 0; std::function<double(double)> in;
    Rig(std::string name, const std::string& more = "", int blk = 128) : id(name), block(blk) { c.sampleRate = SR; c.bpm = 120; c.beat0 = 0; c.taps = true; make(more); in = [](double) { return 0.; }; }
    std::string P(const std::string& more) { char b[200]; snprintf(b, sizeof b, "{\"go\":%g,\"halt\":%g,\"undo\":%g,\"wipe\":%g,\"dry\":0,\"_nbid\":\"%s\"", v[0], v[1], v[2], v[3], id.c_str()); return std::string(b) + (more.empty() ? "" : "," + more) + "}"; }
    void make(const std::string& more) { d.reset(new loopr::Looper(c)); d->init(jv(P(more))); d->ready(); }
    void press(int k) { static const char* const n[4] = {"go", "halt", "undo", "wipe"}; v[k] = v[k] >= 1 ? .5 : 1; d->set(jv(std::string("{\"") + n[k] + "\":" + (v[k] == 1 ? "1" : "0.5") + "}")); }
    void set(const std::string& j) { d->set(jv(j)); }
    void run(double beats) { double left = std::round(beats * 24000); while (left > 0) { const int m = (int)std::min<double>(block, left); Buf x((size_t)m), y((size_t)m), l((size_t)m), r((size_t)m); for (int i = 0; i < m; i++) { x[(size_t)i] = (float)in(t + i); y[(size_t)i] = -.5f * x[(size_t)i]; } c.currentFrame = t; d->process(x.data(), y.data(), l.data(), r.data(), m); L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end()); t += m; left -= m; } }
    int st() const { return d->T->st; } int len() const { return d->T->len; }
};
static double off(const Buf& a, size_t from, size_t to, const std::function<double(double)>& want, double t0) { double e = 0; for (size_t i = from; i < to; i++) e = std::max(e, std::fabs(a[i] - want(t0 + (double)(i - from)))); return e; }
static double jump(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = std::max<size_t>(a, 3); i < b && i < x.size(); i++) m = std::max(m, (double)std::fabs(x[i] - 3 * x[i - 1] + 3 * x[i - 2] - x[i - 3])); return m; }
static double peak(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a; i < b && i < x.size(); i++) m = std::max(m, (double)std::fabs(x[i])); return m; }
int main() {
    const auto tone = [](double hz, double g) { return [hz, g](double t) { return g * std::sin(2 * M_PI * hz * t / SR); }; };
    const auto none = [](double) { return 0.; };
    for (int blk : {128, 37, 1000}) {   // record two bars in time, hear them again
        const std::string tag = ", blocks of " + std::to_string(blk); Rig r("a" + std::to_string(blk), "", blk); r.run(1); check("nothing recorded: silence" + tag, peak(r.L, 0, r.L.size()) == 0 && r.st() == loopr::Empty, 0);
        r.in = [](double t) { return .4 * std::sin(t * .031 + 3 * std::sin(t * .00041)); }; r.press(0); r.run(2.5); check("record waits for the bar" + tag, r.st() == loopr::Waiting, r.st()); r.run(1);
        check("and starts on it" + tag, r.st() == loopr::Recording, r.st()); r.run(6); r.press(0); r.run(2); check("two bars long" + tag, r.st() == loopr::Playing && r.len() == 192000, r.len());
        const auto rec = r.in; r.in = none; const size_t a = 96000 + 192000 * 2; r.run(20); const size_t f = a + 400;
        check("plays exactly what came in" + tag, off(r.L, f, f + 191000, rec, 96000 + 400) < 1e-6, off(r.L, f, f + 191000, rec, 96000 + 400));
        check("the right side too" + tag, std::fabs(r.R[f] + .5 * r.L[f]) < 1e-6, 0);
    }
    {   Rig r("late"); r.in = tone(200, .3); r.press(0); r.run(4 + 4.2); r.press(0); r.run(.1); check("a press a little late still ends on the bar", r.st() == loopr::Playing && r.len() == 192000, r.len()); r.in = none; const size_t n = r.L.size(); r.run(8); check("and plays in time, dB off", off(r.L, n + 24000, n + 90000, [&](double t) { return .3 * std::sin(2 * M_PI * 200 * t / SR); }, (double)n + 24000) < 1e-3, 0); }
    {   // layers, undo, redo
        Rig r("lay"); r.in = tone(100, .2); r.press(0); r.run(.01); r.run(3.99); r.run(4 - .01); r.press(0); r.run(1.01); r.in = none; r.run(3); const size_t one = r.L.size(); r.run(4); const double p1 = peak(r.L, one, r.L.size());
        r.press(0); r.in = tone(300, .2); r.run(4); r.press(0); r.in = none; r.run(1); const size_t two = r.L.size(); r.run(4); const double p2 = peak(r.L, two, r.L.size());
        check("a layer on top is heard", p2 > p1 * 1.4, p2 / p1); r.press(2); r.run(1); const size_t n3 = r.L.size(); r.run(4); check("undo takes it away", off(r.L, n3, n3 + 90000, [&](double t) { return (double)r.L[one + (size_t)std::fmod(t - (double)one, 96000)]; }, (double)n3) < 1e-5, 0);
        r.press(2); r.run(1); const size_t n4 = r.L.size(); r.run(4); check("and brings it back", std::fabs(peak(r.L, n4, r.L.size()) - p2) < 1e-3, peak(r.L, n4, r.L.size()) - p2);
        r.press(2); r.run(.5); r.press(0); r.in = tone(700, .1); r.run(2); r.press(0); r.in = none; r.run(.5); r.press(2); r.run(1); const size_t n5 = r.L.size(); r.run(4);
        check("a new layer after an undo leaves the old one gone", off(r.L, n5, n5 + 90000, [&](double t) { return (double)r.L[one + (size_t)std::fmod(t - (double)one, 96000)]; }, (double)n5) < 1e-5, 0);
        const double calm = jump(r.L, one, one + 96000); check("no click in all of it", jump(r.L, 110000, r.L.size()) < calm * 3 + 6e-3, jump(r.L, 110000, r.L.size()));
        r.make(""); r.run(1); check("a device made anew goes on with the loop", r.st() == loopr::Playing && peak(r.L, r.L.size() - 20000, r.L.size()) > .1, r.st());
        const size_t n6 = r.L.size(); r.run(4); check("in the same place", off(r.L, n6, n6 + 90000, [&](double t) { return (double)r.L[one + (size_t)std::fmod(t - (double)one, 96000)]; }, (double)n6) < 1e-5, 0);
        r.v[1] = r.v[1] >= 1 ? .5 : 1; r.make(""); r.run(1); check("a press that comes with a new device counts", r.st() == loopr::Stopped && peak(r.L, r.L.size() - 20000, r.L.size()) == 0, r.st());
        r.press(1); r.run(.5); check("stop again plays, in its place in the song", r.st() == loopr::Playing && off(r.L, r.L.size() - 5000, r.L.size(), [&](double t) { return (double)r.L[one + (size_t)std::fmod(t - (double)one, 96000)]; }, (double)r.L.size() - 5000) < 1e-5, r.st());
        const double back = r.t; r.t -= 24000 * 2; r.run(1); { const size_t e = r.L.size(); check("the song jumps back two beats, the loop too", off(r.L, e - 5000, e, [&](double t) { return (double)r.L[one + (size_t)std::fmod(t - 48000. + 960000 - (double)one, 96000)]; }, (double)e - 5000) < 1e-5, back); }
        r.press(3); r.run(1); check("wipe empties it", r.st() == loopr::Empty && peak(r.L, r.L.size() - 20000, r.L.size()) == 0, r.st());
    }
    {   // speeds and backwards
        Rig r("spd"); r.in = tone(440, .3); r.press(0); r.run(4); r.run(4); r.press(0); r.run(.02); r.in = none; r.run(2);
        const auto hz = [&](double beats) { r.run(.5); const size_t a = r.L.size(); r.run(beats); int n = 0; for (size_t i = a + 1; i < r.L.size(); i++) n += r.L[i - 1] < 0 && r.L[i] >= 0; return n / (beats * .5); };
        r.set("{\"speed\":\"half\"}"); double h = hz(2); check("half speed: an octave down", std::fabs(h - 220) < 3, h); r.set("{\"speed\":\"double\"}"); h = hz(2); check("double: an octave up", std::fabs(h - 880) < 5, h);
        check("double is as loud", std::fabs(peak(r.L, r.L.size() - 9600, r.L.size()) - .3) < .02, peak(r.L, r.L.size() - 9600, r.L.size()));
        r.set("{\"speed\":1,\"rev\":1}"); h = hz(2); check("backwards: the same tone", std::fabs(h - 440) < 3, h); r.set("{\"rev\":0}"); r.run(1); const size_t e = r.L.size(); r.run(1);
        check("back to normal: in its place in the song", off(r.L, e, e + 20000, tone(440, .3), (double)e) < 2e-3, off(r.L, e, e + 20000, tone(440, .3), (double)e));
        check("no click on any of these", jump(r.L, 200000, r.L.size()) < .02, jump(r.L, 200000, r.L.size()));
        for (const char* s : {"\"speed\":0", "\"speed\":2", "\"rev\":1,\"speed\":1"}) { r.set(std::string("{") + s + "}"); r.run(1); r.press(0); r.in = tone(150, .2); r.run(6); r.press(0); r.in = none; r.run(1); const size_t q = r.L.size(); r.run(16); check(std::string("a layer at ") + s + " holds together", jump(r.L, q, r.L.size()) < .02 && peak(r.L, q, r.L.size()) > .4, peak(r.L, q, r.L.size())); r.press(2); r.run(1); }
    }
    {   // free of the beat, and the seam
        Rig r("free", "\"sync\":0"); r.in = tone(333.3, .3); r.run(.3); r.press(0); r.run(1.37); r.press(0); r.run(.1); check("at once: as long as it was", r.st() == loopr::Playing && r.len() == 32880, r.len()); r.in = none; r.run(6); check("the seam does not click", jump(r.L, 41000, r.L.size()) < 6e-3, jump(r.L, 41000, r.L.size()));
        r.press(0); r.set("{\"keep\":50}"); r.run(1.37 * 6); check("Keep 50 %: it fades while on top", peak(r.L, r.L.size() - 20000, r.L.size()) < .02, peak(r.L, r.L.size() - 20000, r.L.size()));
    }
    {   Rig r("early", "\"early\":20"); r.in = [](double t) { return std::fmod(t - 960, 24000) == 0 ? .5 : 0; }; r.run(.5); r.press(0); r.run(3.5 + 4); r.press(0); r.run(.5); r.in = none; r.run(7.5); const size_t q = r.L.size(); r.run(4); double at = -1; for (size_t i = q; i < r.L.size(); i++) if (r.L[i] > .4) { at = (double)((i - q) % 24000); break; } check("Earlier 20 ms: hits that came late sit on the beat", at == 0, at); }
    {   Rig r("long", "\"sync\":0"); r.in = tone(100, .2); r.press(0); r.run(121); check("a minute is the most, then it plays", r.st() == loopr::Playing && r.len() == 60 * 48000, r.len()); r.press(0); r.run(.01); r.press(0); r.run(2); float o[64]; uint32_t s; check("its report", r.d->drRead(o, s) == 55 && o[0] == 3 && o[2] == 60 && o[20] > .15, o[20]); }
    {   Rig r("x"); RenderContext c; c.sampleRate = SR; loopr::Looper e(c); e.init(jv("{\"go\":1,\"_nbid\":\"x\"}")); e.ready(); Buf z(128, .3f), l(128), q(128); e.process(z.data(), z.data(), l.data(), q.data(), 128); check("an export lets the sound pass", l == z && !e.T, 0);
        Rig g("open"); g.v[0] = 1; g.make(""); g.run(4); check("(a tape that is there already hears the change)", g.st() != loopr::Empty, g.st()); Rig k("fresh"); k.d.reset(); loopr::shelf().list.clear(); k.v[0] = 1; k.make(""); k.run(5); check("a song that is opened does not begin to record", k.st() == loopr::Empty, k.st()); }
    {   Rig r("cpu"); r.in = tone(200, .2); r.press(0); r.run(8); r.press(0); r.run(1); r.press(0); const auto t0 = std::chrono::steady_clock::now(); r.L.reserve(3000000); r.run(60); printf("     %.2f %% of a core\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 30 * 100); }
    printf("%d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
