// The effects as the app builds them (deviceRegistry), one check per fault that was repaired: build/aldevicecheck
#include "../engine/core/device.h"
#include "../engine/core/graph.h"
#include "../engine/core/json_value.h"
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace al { void registerCoreDevices(); }
using namespace al;

static const double SR = 48000;
static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) { total++; if (!ok) fails++; printf("%s %-78s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v); }
static JValue jv(const std::string& s) { JValue v; std::string e; if (!parseJson(s, v, e)) { fprintf(stderr, "bad json %s\n", s.c_str()); exit(2); } return v; }

struct Sound { std::vector<float> l, r; };
static Sound make(double sec, const std::function<double(double)>& f) {   // the same on both sides, f of the time in seconds
    Sound s; s.l.resize((size_t)(sec * SR)); for (size_t i = 0; i < s.l.size(); i++) s.l[i] = (float)f(i / SR); s.r = s.l; return s;
}
// `next`: other settings from frame `at` on
static Sound run(const char* type, const std::string& p, const Sound& in, const std::string& next = "", size_t at = 0, bool mono = false) {
    RenderContext c; c.sampleRate = SR; c.quantum = 128; c.bpm = 120;
    auto proc = deviceRegistry().at(type)(c); proc->init(jv(p)); proc->ready(); proc->monoIn = mono;
    WorkletShell sh(std::move(proc), c, Chain::jumps(type)); Sound o; o.l.resize(in.l.size()); o.r.resize(in.l.size());
    for (size_t i = 0; i + 128 <= in.l.size(); i += 128) {
        if (!next.empty() && i == at / 128 * 128) sh.set(jv(next));
        c.currentFrame = (double)i; sh.process(&in.l[i], &in.r[i], &o.l[i], &o.r[i], 128);
    }
    return o;
}
static double top(const std::vector<float>& x, double a, double b) { double m = 0; for (size_t i = (size_t)(a * SR); i < (size_t)(b * SR) && i < x.size(); i++) m = std::max(m, (double)std::fabs(x[i])); return m; }
static double dB(double v) { return 20 * std::log10(std::max(v, 1e-9)); }
// the loudest frame between two times, counted from `from`
static double where(const std::vector<float>& x, double a, double b, double from) {
    size_t k = (size_t)(a * SR); for (size_t i = k; i < (size_t)(b * SR) && i < x.size(); i++) if (std::fabs(x[i]) > std::fabs(x[k])) k = i;
    return (double)k - from * SR;
}
// how much a sound jumps: the strongest second difference of the output, against the strongest one of an undisturbed stretch
static double kink(const std::vector<float>& x, double a, double b) { double m = 0; for (size_t i = (size_t)(a * SR) + 2; i < (size_t)(b * SR); i++) m = std::max(m, (double)std::fabs(x[i] - 2 * x[i - 1] + x[i - 2])); return m; }

static void timeless() {
    Sound hit = make(4, [](double t) { return t == 0 || std::fabs(t - 1.5) < 1e-9 ? .5 : 0; });
    const std::string base = "\"sync\":\"1/8\",\"feedback\":60,\"mix\":100,\"lowcut\":20,\"highcut\":20000,\"drive\":0,\"wow\":0,\"tape\":0,\"diff\":0,\"duck\":0";
    for (const char* q : {"", "clean", "eco"}) {
        const Sound o = run("tdelay", "{" + base + ",\"width\":0,\"ping\":false,\"_sq\":\"" + q + "\"}", hit); double worst = 0;
        for (int k = 1; k <= 5; k++) for (double t0 : {0., 1.5}) if (t0 > 0 || k <= 4) worst = std::max(worst, std::fabs(where(o.l, t0 + .25 * k - .02, t0 + .25 * k + .05, t0 + .25 * k)));
        check(std::string("Timeless Delay: every repeat on its beat, from the song's start (frames), quality '") + q + "'", worst <= 3, worst);
    }
    const Sound o = run("tdelay", "{" + base + ",\"width\":100,\"ping\":true}", hit);
    double right = -200, wrong = -200;
    for (int k = 1; k <= 4; k++) {
        const double a = 1.5 + .25 * k - .01, b = a + .05; const double l = top(o.l, a, b), r = top(o.r, a, b);
        if (k == 2) right = dB(r); wrong = std::max(wrong, dB(k & 1 ? r / l : l / r));
    }
    check("Timeless Delay: Ping-pong's second repeat is on the right (dB)", right > -30, right);
    check("Timeless Delay: Ping-pong's repeats change sides (dB on the other side)", wrong < -60, wrong);
}
static void sidechain() {
    const Sound flat = make(4, [](double) { return .25; });
    const Sound o = run("side", "{\"depth\":80,\"shape\":45,\"sync\":\"1/4\",\"punch\":0,\"sustain\":0}", flat);
    double d = 0; for (size_t i = 200; i < (size_t)(.5 * SR); i++) d = std::max(d, (double)std::fabs(o.l[i] - o.l[i + (size_t)(.5 * SR)]));
    check("Sidechain: the first beat pumps like the second", d < 1e-4, d);
    check("Sidechain: never louder than the sound that comes in", top(o.l, 0, 4) <= .25001, top(o.l, 0, 4) / .25);
    double step = 0; for (size_t i = (size_t)(.4 * SR); i < (size_t)(.6 * SR); i++) step = std::max(step, (double)std::fabs(o.l[i] - o.l[i - 1]) / .25);
    check("Sidechain: goes down smoothly (the largest step in one frame)", step < .08, step);
}
static std::string band(const char* t, double f, double g, const std::string& more = "") {
    return std::string("{\"on\":1,\"t\":\"") + t + "\",\"f\":" + std::to_string(f) + ",\"g\":" + std::to_string(g) + ",\"q\":0.7,\"sl\":24" + more + "}";
}
static void proEq() {
    const Sound tone = make(2, [](double t) { return .25 * std::sin(6.283185307179586 * 110 * t); });
    const std::string hp = band("highpass", 90, 0), bell = band("peaking", 300, -3), shelf = band("highshelf", 9000, 4);
    auto eq = [](const std::string& a) { return "{\"bands\":[" + a + "]}"; };
    const std::string from = eq(hp + "," + bell + "," + shelf);
    const struct { const char* n; std::string to; } T[] = {{"a high pass off", eq(band("highpass", 90, 0, ",\"on\":0") + "," + bell + "," + shelf)}, {"another slope", eq(band("highpass", 90, 0, ",\"sl\":48") + "," + bell + "," + shelf)},
        {"a band alone", eq(hp + "," + band("peaking", 300, -3, ",\"solo\":1") + "," + shelf)}, {"a band on the side only", eq(hp + "," + band("peaking", 300, -3, ",\"pl\":\"s\"") + "," + shelf)}};
    for (auto& t : T) {
        const Sound o = run("eq", from, tone, t.to, (size_t)SR); const double v = kink(o.l, .99, 1.05) / kink(tone.l, .5, .9);
        check(std::string("Pro EQ: no click, ") + t.n + " (times the tone's own bend)", v < 3, v);
    }
    const Sound o = run("eq", eq(band("highshelf", 7000, 3, ",\"pl\":\"s\"")), tone, "", 0, true);
    check("Pro EQ: a mono sound stays in the middle with a band on the sides (right to left)", std::fabs(top(o.r, .5, 1) / top(o.l, .5, 1) - 1) < 1e-3, top(o.r, .5, 1) / top(o.l, .5, 1));
}
// a mode, a type or a switch changed while the sound plays: the highs above 7 kHz of a low tone show a click
static double hiss(const std::vector<float>& x, double a, double b) {
    double z[3][2] = {}, m = 0; const double w = std::tan(3.141592653589793 * 7000 / SR);
    for (size_t i = (size_t)((a - .02) * SR); i < (size_t)(b * SR) && i < x.size(); i++) {
        double v = x[i];
        for (int k = 0; k < 3; k++) {
            const double q = 2 * std::cos(3.141592653589793 * (2 * k + 1) / 12), n = 1 / (1 + q * w + w * w), y = n * v + z[k][0];
            z[k][0] = -2 * n * v - 2 * (w * w - 1) * n * y + z[k][1]; z[k][1] = n * v - (1 - q * w + w * w) * n * y; v = y;
        }
        if (i > (size_t)(a * SR)) m = std::max(m, std::fabs(v));
    }
    return m;
}
static void choices() {
    const Sound tone = make(1.5, [](double t) { return .3 * std::sin(6.283185307179586 * 110 * t); });
    const struct { const char *type, *from, *to; } T[] = {{"filter2", "\"model\":\"svf24\",\"freq\":800", "\"model\":\"comb\""}, {"afilt", "\"type\":\"lp24\",\"freq\":900", "\"type\":\"hp12\""},
        {"limit", "\"style\":\"punchy\"", "\"style\":\"aggressive\""}, {"chorus", "\"mode\":\"chorus\"", "\"mode\":\"flanger\""}, {"clip", "\"os\":2", "\"ph\":\"lin\""},
        {"util", "\"bmf\":0", "\"bmf\":200"}, {"imager", "\"solo\":\"\"", "\"solo\":\"side\""}, {"fshift", "\"mode\":\"shift\",\"shift\":30", "\"mode\":\"both\""}};
    for (auto& t : T) {
        const std::string a = std::string("{") + t.from + "}", b = std::string("{") + t.to + "}", c = std::string("{") + t.from + "," + t.to + "}";
        const double v = dB(hiss(run(t.type, a, tone, b, (size_t)SR).l, .99, 1.08)), still = dB(std::max(hiss(run(t.type, a, tone).l, .9, 1), hiss(run(t.type, c, tone).l, 1, 1.1)));
        check(std::string("No click when a choice changes: ") + t.type + " (dB, highs)", v < std::max(-46., still + 6), v);
    }
}

int main() {
    registerCoreDevices();
    timeless(); sidechain(); proEq(); choices();
    printf("device_check: %d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
