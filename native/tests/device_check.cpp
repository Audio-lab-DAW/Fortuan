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
// Swing and Lean of the simple echoes: 1/8 at 120 is 250 ms, Swing 60 % moves every second echo by 50 ms, Lean 40 % all by 50 ms
static void groove() {
    const Sound hit = make(4, [](double t) { return std::fabs(t - 1) < 1e-9 ? .5 : 0; }), tone = make(3, [](double t) { const double in = std::min(1., t / .2); return .3 * in * in * (3 - 2 * in) * std::sin(6.283185307179586 * 110 * t); });   // it fades in: a hard start would tick in every echo
    for (const char* d : {"delay", "tdelay"}) for (int ping : {0, 1}) {
        const std::string base = std::string("{\"sync\":\"1/8\",\"feedback\":70,\"mix\":100,\"lowcut\":20,\"highcut\":20000,\"drive\":0,\"wow\":0,\"width\":0,\"ping\":") + (ping ? "true" : "false");
        const std::string name = std::string(d) + (ping ? ", Ping-pong" : ""); const Sound plain = run(d, base + "}", hit);
        for (int swing : {0, 60, -60}) for (int lean : {0, 40, -40}) {
            if (!swing && !lean) continue;
            const Sound o = run(d, base + ",\"swing\":" + std::to_string(swing) + ",\"lean\":" + std::to_string(lean) + "}", hit); double late = 0, loud = 0;
            for (int k = 1; k <= 8; k++) {
                const bool even = k % 2 == 0; const double t0 = 1 + .25 * k, t = t0 + (even ? swing / 60. * .05 : 0) + lean / 40. * .05;
                const auto &x = ping && even ? o.r : o.l, &y = ping && even ? plain.r : plain.l;
                late = std::max(late, std::fabs(where(x, t - .02, t + .02, t) - where(y, t0 - .02, t0 + .02, t0))); loud = std::max(loud, std::fabs(dB(top(x, t - .02, t + .02) / top(y, t0 - .02, t0 + .02))));
            }
            check(name + ": Swing " + std::to_string(swing) + ", Lean " + std::to_string(lean) + ": eight echoes in place (frames)", late < .5, late);
            check(name + ": ... as loud as without (dB)", loud < .1, loud);
        }
        const std::string b0 = base.substr(0, base.find("\"highcut\":20000")) + "\"highcut\":6000" + base.substr(base.find("\"highcut\":20000") + 15);
        for (const char* s : {",\"swing\":70", ",\"lean\":-60", ",\"swing\":-50,\"lean\":80"}) {
            const double still = std::max(hiss(run(d, b0 + "}", tone).l, .8, 2.6), hiss(run(d, b0 + s + "}", tone).l, .8, 2.6));   // Drive bends the tone, so its own highs count
            const double on = hiss(run(d, b0 + "}", tone, std::string("{") + (s + 1) + "}", (size_t)SR).l, .99, 1.6), off = hiss(run(d, b0 + s + "}", tone, "{\"swing\":0,\"lean\":0}", (size_t)SR).l, .99, 1.6);
            check(name + ": no click, " + (s + 1) + " on and off (dB, highs)", dB(std::max(on, off)) < std::max(-60., dB(still) + 6), dB(std::max(on, off)));
        }
    }
}
// how strong one frequency is between two times (dB, 0 = a sine that fills the scale)
static double tone(const std::vector<float>& x, double f, double a, double b) {
    double c = 0, s = 0, w = 0;
    for (size_t i = (size_t)(a * SR); i < (size_t)(b * SR); i++) { const double t = (i / SR - a) / (b - a), h = .5 - .5 * std::cos(6.283185307179586 * t), p = 6.283185307179586 * f * i / SR; c += h * x[i] * std::cos(p); s += h * x[i] * std::sin(p); w += h; }
    return dB(2 * std::hypot(c, s) / w);
}
static Sound sine(double f, double level, bool against = false) {
    Sound s = make(2, [&](double t) { return level * std::sin(6.283185307179586 * f * t); }); if (against) for (float& v : s.r) v = -v; return s;
}
static void modulation() {
    for (double f : {50., 300., 9000.}) {
        const Sound o = run("fshift", "{\"shift\":20,\"mode\":\"shift\",\"mix\":100}", sine(f, .5)); const double up = tone(o.l, f + 20, 1, 2), down = tone(o.l, f - 20, 1, 2);
        check("Frequency Shifter: " + std::to_string((int)f) + " Hz up by 20, whole (dB lost)", std::fabs(up - dB(.5)) < .1, up - dB(.5));
        check("Frequency Shifter: " + std::to_string((int)f) + " Hz up by 20, nothing down there (dB)", down - up < -50, down - up);
    }
    // the second beat once more in the third one's place, an octave up
    const Sound two = make(2, [](double t) { return .5 * std::sin(6.283185307179586 * (t < .5 ? 300 : t < 1 ? 700 : 2000) * t); });
    const Sound o = run("tstop", "{\"fx\":\"double\",\"rate\":\"1/4\",\"slen\":\"1/16\",\"steps\":[0,0,1,0]}", two);
    check("Tape Stop: Double plays the last step at double speed (dB)", tone(o.l, 1400, 1.05, 1.2) > -9, tone(o.l, 1400, 1.05, 1.2));
    double d = 0; for (size_t i = (size_t)(1.51 * SR); i < (size_t)(1.9 * SR); i++) d = std::max(d, (double)std::fabs(o.l[i] - two.l[i]));
    check("Tape Stop: the song itself outside its steps", d == 0, d);
    const Sound hits = make(2, [](double t) { return std::fmod(t, .25) < 1e-9 ? .5 : 0; }), v = run("vocoder", "{\"mix\":0}", hits);
    check("Vocoder: the dry sound is as late as it says (frames)", std::fabs(where(v.l, .5, .7, .5) - std::lround(.00445 * SR)) < 1, where(v.l, .5, .7, .5));
}
// after a sound has ended nothing goes on by itself
static void silence() {
    Sound burst = make(16, [](double t) { return t < 1 ? .5 * std::sin(6.283185307179586 * 90 * t) * (.6 + .4 * std::sin(40 * t)) : 0; });
    const struct { const char *name, *type, *p; double at; } T[] = {
        {"Clouds with much feedback", "clouds", "{\"pos\":300,\"size\":300,\"dens\":60,\"scat\":20,\"smooth\":80,\"fb\":90,\"mix\":100}", 14},
        {"Synapse, drums with bright hats", "snps", "{\"m\":\"drums\",\"mix\":100,\"noise\":6,\"s1\":1.5}", 4},
        {"Filament's reed", "fila", "{\"body\":\"Tube (reed)\",\"mode\":\"Effect\",\"exc\":\"Audio\",\"mix\":100,\"sd\":1,\"kv\":1}", 4}};
    for (auto& t : T) { const double v = dB(top(run(t.type, t.p, burst).l, t.at, 16)); check(std::string("Silent again after the sound: ") + t.name + " (dB)", v < -80, v); }
    // what Mix leaves of the sound stays left and right
    Sound left = sine(300, .3); std::fill(left.r.begin(), left.r.end(), 0.f);
    const double r = dB(top(run("snps", "{\"m\":\"none\",\"mix\":50}", left).r, 1, 2));
    check("Synapse: the dry side of Mix stays on its side (dB on the other)", r < -80, r);
}
static void detectors() {
    const std::string g = "{\"thr\":-30,\"mode\":\"gate\",\"floor\":-80}", e = "{\"thr\":-40,\"mode\":\"wide\"}";
    const double a = top(run("gate", g, sine(200, .3)).l, 1, 2), b = top(run("gate", g, sine(200, .3, true)).l, 1, 2);
    check("Gate: opens for a sound whose sides cancel out", std::fabs(b / a - 1) < .01 && a > .2, b / a);
    const double c = top(run("deess", e, sine(6500, .3)).l, 1, 2), f = top(run("deess", e, sine(6500, .3, true)).l, 1, 2);
    check("De-Esser: hears an s whose sides cancel out", std::fabs(f / c - 1) < .01 && c < .2, f / c);
    const Sound low = sine(2000, .1); const std::string p = ",\"type\":\"lp24\",\"freq\":100,\"reso\":0,\"mix\":50,\"out\":0}";
    const double x = top(run("afilt", "{\"drive\":0" + p, low).l, 1, 2), y = top(run("afilt", "{\"drive\":60" + p, low).l, 1, 2);
    check("Auto Filter: Drive leaves the dry side of Mix alone (dB)", std::fabs(dB(y / x)) < .5, dB(y / x));
}
static void levels() {
    // a tone at a quarter of the rate whose samples all stand at 0.707 of its real height
    const Sound hot = make(1, [](double t) { return 1.4 * std::sin(6.283185307179586 * 12000 * t + .785398163397448); });
    for (const char* st : {"transparent", "punchy", "aggressive", "tp4"}) {
        const double v = dB(top(run("limit", std::string("{\"gain\":6,\"ceil\":-1,\"tp\":true,\"style\":\"") + st + "\"}", hot).l, .2, 1) * std::sqrt(2.0));
        check(std::string("Limiter: the true peak stays under a Ceiling of -1 dB, style ") + st + " (dB)", v < -.9, v);
    }
    int held[2] = {0, 0};
    for (int k = 0; k < 2; k++) {   // a rising line, 0.1 s of it: how many steps Downsample leaves
        RenderContext c; c.sampleRate = SR * (k + 1); c.quantum = 128; c.bpm = 120;
        auto proc = deviceRegistry().at("crush")(c); proc->init(jv("{\"bits\":24,\"rate\":8,\"mix\":100}")); proc->ready();
        float x[128], l[128], r[128], was = -1; const int n = (int)(.1 * c.sampleRate);
        for (int i = 0; i + 128 <= n; i += 128) { for (int j = 0; j < 128; j++) x[j] = (float)(i + j) / n * .5f; proc->process(x, x, l, r, 128); for (float v : l) { if (v != was) held[k]++; was = v; } }
    }
    check("Bitcrusher: Downsample leaves as many steps a second at 96 kHz as at 48", std::abs(held[0] - held[1]) < 12 && held[0] > 500, held[1] - held[0]);
}

// a dial or a type that jumps in the middle of a sound (measured on 1.868): what rings on gets no louder and there is no step
static void jumps() {
    const Sound low = make(2, [](double t) { return .04 * std::sin(6.283185307179586 * 220 * t) * std::min(1.0, t / .05); });
    for (const char* b : {"75", "100"}) {
        const std::string p = "{\"mode\":\"Effect\",\"exc\":\"Audio\",\"mix\":100,\"bright\":"; const size_t at = (size_t)(SR / 128) * 128;
        const Sound a = run("rmat", p + "50}", low), o = run("rmat", p + "50}", low, std::string("{\"bright\":") + b + "}", at);
        const double v = dB(top(o.l, 1, 1.2) / top(a.l, .8, 1)); check(std::string("Resonant Matter: Brightness from 50 to ") + b + ", no burst (dB)", v < .5, v);
    }
    const Sound s = sine(220, .3); const std::string t = "{\"time\":0.05,\"feedback\":60,\"mix\":100,\"wow\":0,\"drive\":20,\"highcut\":";
    const Sound o = run("tdelay", t + "4500}", s, "{\"highcut\":18000}", 48000), a = run("tdelay", t + "4500}", s), b = run("tdelay", t + "18000}", s);
    const double k = dB(kink(o.l, .99, 1.1) / std::max(kink(a.l, .99, 1.1), kink(b.l, .99, 1.1))); check("Timeless Delay: High cut opened at once, no step (dB)", k < 12, k);   // 45 when it clicks
    const Sound n = make(3, [](double t) { return .3 * std::sin(6.283185307179586 * 220 * t); }); const std::string e = "{\"mach\":\"Loop\",\"time\":300,\"warm\":60,\"blend\":100,\"wtype\":";
    const Sound x = run("etape", e + "\"Tape\"}", n, "{\"wtype\":\"Press\"}", 96000), y = run("etape", e + "\"Tape\"}", n), z = run("etape", e + "\"Press\"}", n);
    const double q = dB(top(x.l, 2, 2.3) / std::max(top(y.l, 2, 2.3), top(z.l, 2, 2.3))); check("Echo Tape: the type to Press, the echoes on the tape get no louder (dB)", q < 1.5, q);
}

// The Echo that knows the song (dev_echo.h): four beats a second would be 240; at 120 a beat is half a second
static void echo() {
    const std::string base = "{\"sync\":\"note\",\"note\":\"1/4\",\"mach\":\"Clean\",\"str\":0,\"lowc\":20,\"highc\":20000,\"dark\":0,\"rep\":50,\"lev\":0,\"room\":0,\"swing\":0,\"lean\":0,\"side\":\"Middle\",\"width\":0";
    Sound hit = make(6, [](double t) { const double x = std::fmod(t, 1.); return t < 3 && x < .02 ? .4 * std::sin(6.283185307179586 * 800 * x) * std::sin(3.141592653589793 * x / .02) : 0; });   // at 0, 1 and 2 s: beats 0, 2 and 4
    auto at = [&](const Sound& o, double t) { return dB(top(o.l, t - .005, t + .03)); };
    const Sound a = run("ech", base + ",\"feed\":\"all\",\"minds\":0}", hit);
    const double e1 = at(a, .5), e2 = at(a, 3.) , e3 = at(a, 3.5);
    check("Echo: the first echo is as loud as the sound at Level 0 (dB)", std::fabs(e1 - dB(.4)) < 1.5, e1 - dB(.4)); check("Echo: Repeats 50 % halves every echo (dB)", std::fabs(e2 - e3 - 6) < 1, e2 - e3);
    // only the second hit is a throw: the way in is open from beat 2 to beat 4
    const Sound b = run("ech", base + ",\"feed\":\"own\",\"minds\":0,\"ev\":[-1000000,0,2,1,4,0]}", hit);
    check("Echo: a note that is no throw leaves no echo (dB)", at(b, .5) < -80, at(b, .5)); check("Echo: a throw echoes (dB)", std::fabs(at(b, 1.5) - e1) < 1, at(b, 1.5) - e1);
    check("Echo: after the throw the way in is closed (dB)", at(b, 2.5) < at(b, 1.5) - 12, at(b, 2.5) - at(b, 1.5));
    const Sound h = run("ech", base + ",\"feed\":\"own\",\"minds\":0,\"hold\":1,\"ev\":[-1000000,0]}", hit); check("Echo: Throw held opens it (dB)", std::fabs(at(h, .5) - e1) < 1, at(h, .5) - e1);
    // the chord changes at beat 2.5 (1.25 s): the hit at 1 s does not fit the next chord, its echo at 1.5 s steps back; one that fits rings on
    const Sound f = run("ech", base + ",\"feed\":\"all\",\"minds\":1,\"ev\":[-1000000,1,1.5,3,2.5,5]}", hit), g = run("ech", base + ",\"feed\":\"all\",\"minds\":1,\"ev\":[-1000000,1,2.5,5]}", hit), z = run("ech", base + ",\"feed\":\"all\",\"minds\":0,\"ev\":[-1000000,1,2.5,5]}", hit);
    const double first = dB(top(z.l, 1.495, 1.53)), back = dB(top(f.l, 1.495, 1.53)), on = dB(top(g.l, 1.495, 1.53));
    check("Echo: a note that is not in the next chord steps back (dB)", back - first < -8 && back - first > -16, back - first); check("Echo: a note that is in it rings on (dB)", std::fabs(on - first) < .5, on - first);
    // Make room: a steady tone holds its echoes down by 20 dB, after it they come up
    const Sound tone = make(4, [](double t) { return t < 2 ? .3 * std::sin(6.283185307179586 * 300 * t) : 0; }); double most[2];
    for (int k = 0; k < 2; k++) { const Sound o = run("ech", base + ",\"feed\":\"all\",\"minds\":0,\"room\":" + (k ? "100}" : "0}"), tone); std::vector<float> w(o.l.size()); for (size_t i = 0; i < w.size(); i++) w[i] = o.l[i] - tone.l[i]; most[k] = dB(top(w, 1.2, 1.9)); if (k) { const double up = dB(top(w, 2.6, 2.95)); check("Echo: with Make room the echoes come up in the gap (dB over before)", up - most[1] > 8, up - most[1]); } }
    check("Echo: Make room 100 % holds the echoes down by 20 dB", std::fabs(most[1] - most[0] + 20) < 1.5, most[1] - most[0]);
    // no click: a throw in the middle of a tone, a chord change in the middle of an echo
    const Sound t2 = make(3, [](double t) { return .3 * std::sin(6.283185307179586 * 110 * t); }); const Sound c1 = run("ech", base + ",\"feed\":\"own\",\"minds\":1,\"ev\":[-1000000,0,1,3,2.6,5,3.3,8]}", t2);
    const double v = dB(hiss(c1.l, .4, 2.9)); check("Echo: no click when throws open, close and chords change (dB, highs)", v < -46, v);
}

int main() {
    registerCoreDevices(); echo();
    timeless(); groove(); sidechain(); proEq(); choices(); modulation(); detectors(); silence(); levels(); jumps();
    printf("device_check: %d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
