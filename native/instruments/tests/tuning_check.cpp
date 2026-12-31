// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The song's own tuning (engine/core/key_tuning.h): the text is read right, a song without one sounds the same to the bit, and every
// instrument that plays keys follows. A tuning that lifts all keys by 100 cents must make key 60 sound as key 61 does without it.
// ./tuning_check [instrument]   ./tuning_check print   (a number for the sound of each instrument, to compare two builds)
#include "../instrument.h"
#include <cstdio>
#include <cstring>
#include <random>
using namespace al::inst;
static std::vector<float> run(const std::string& name, int seed, int up, const char* tun, bool legato, const char* json = nullptr) {
    auto I = makeInstrument(name); I->prepare(48000);
    std::mt19937 g((unsigned)seed * 7919u);
    if (seed) for (auto& p : I->params()) { const double u = (g() % 1000) / 999.0; if (g() % 3 == 0) I->set(p.key, p.min + (p.max - p.min) * u); }
    if (legato) { for (const char* k : {"mono", "leg"}) I->set(k, 1); for (const char* k : {"vm", "gm", "mono"}) I->setText(k, k[0] == 'v' ? "Legato" : "a"); I->set("glide", .05); I->set("gl", .05); }
    al::JValue none; std::string err; if (json) al::parseJson(json, none, err); I->setJson(none);
    if (json) I->setText("kind", none["kind"].s);
#ifndef NO_TUNING
    if (tun) I->setTuning(tun);
#endif
    const int Q = 128; float L[Q], R[Q]; std::vector<float> o;
    struct N { long on, off; int p; } notes[] = {{0, 14000, 60 + up}, {12000, 40000, 55 + up}, {24000, 36000, 67 + up}};
    for (long pos = 0; pos < 48000; pos += Q) {
        for (auto& x : notes) {
            if (x.on >= pos && x.on < pos + Q) I->noteOn((int)(x.on - pos), x.p, .8, x.off - x.on);
            if (x.off >= pos && x.off < pos + Q) I->noteOff((int)(x.off - pos), x.p);
        }
        I->songPos(pos, 0); I->process(L, R, Q);
        o.insert(o.end(), L, L + Q); o.insert(o.end(), R, R + Q);
    }
    return o;
}
static double alike(const std::vector<float>& a, const std::vector<float>& b) {
    double x = 0, y = 0, z = 0; for (size_t i = 0; i < a.size(); i++) { x += (double)a[i] * b[i]; y += (double)a[i] * a[i]; z += (double)b[i] * b[i]; }
    return y > 0 && z > 0 ? x / std::sqrt(y * z) : y == z ? 1 : 0;
}
// how much of each quarter tone is in it: for instruments whose chance or measured strings are other ones on every key
static std::vector<float> tones(const std::vector<float>& o) {
    const int N = 16384; std::vector<float> x(N), r; const size_t at = 26000 / 128 * 256;   // left, block by block
    for (int i = 0; i < N; i++) x[(size_t)i] = o[at + (size_t)(i / 128) * 256 + (size_t)(i % 128)] * (float)(.5 - .5 * std::cos(6.283185307 * i / N));
    for (int q = 0; q < 200; q++) { const double w = 6.283185307 * 110 * std::exp2(q / 48.0) / 48000, k = 2 * std::cos(w); double a = 0, b = 0; for (float f : x) { const double t = f + k * a - b; b = a; a = t; } r.push_back((float)std::sqrt(std::max(0.0, a * a + b * b - k * a * b))); }
    return r;
}
int main(int c, char** v) {
    if (c > 1 && !std::strcmp(v[1], "print")) {
        for (auto& kv : instrumentRegistry()) for (int s = 0; s < 6; s++) {
            const auto o = run(kv.first, s, 0, nullptr, s == 5); uint64_t h = 1469598103934665603ull;
            for (float f : o) { uint32_t u; std::memcpy(&u, &f, 4); h = (h ^ u) * 1099511628211ull; }
            std::printf("%s %d %016llx\n", kv.first.c_str(), s, (unsigned long long)h);
        }
        return 0;
    }
#ifndef NO_TUNING
    int bad = 0; auto ok = [&](bool y, const std::string& t) { std::printf("%s %s\n", y ? "ok  " : "FAIL", t.c_str()); bad += !y; };
    {
        al::KeyTuning t; ok(!t.on && t.at(61) == 61 && t.at(-5) == -5, "no tuning: the key itself");
        bool same = t.read("60 0 100000 200000 300000 400000 500000 600000 700000 800000 900000 1000000 1100000 1200000"); for (int k = 0; k < 128; k++) same = same && t.at(k) == k;
        ok(same, "twelve equal steps: every key where it was, to the bit");
        ok(t.read("62 0 111731 203910 315641 386314 498045 590224 701955 813686 884359 996090 1088269 1200000") && t.at(62) == 62 && std::fabs(t.at(69) - 69.01955) < 1e-9 && std::fabs(t.at(61) - 60.88269) < 1e-9 && std::fabs(t.at(50) - 50) < 1e-9, "pure steps from D: the fifth 1.96 cents wide, the key below and an octave down right");
        ok(t.read("60 0 146304 292608 438913 585217 731521 877825 1024130 1170434 1316738 1463042 1609347 1755651 1901955") && std::fabs(t.at(73) - 79.01955) < 1e-9 && std::fabs(t.at(47) - 40.98045) < 1e-9, "thirteen steps that begin again at a twelfth");
        bool none = true; for (const char* s : {"", "60", "60 0", "x", "60 0 100 zz", "200 0 1200000", "60 0 0", "60 0 -5"}) none = none && !t.read(s) && t.at(64) == 64;
        ok(none, "what is not a tuning changes nothing");
    }
    const std::string lift = "60 100000 100000 200000 300000 400000 500000 600000 700000 800000 900000 1000000 1100000 1200000";
    for (auto& kv : instrumentRegistry()) {
        if (c > 1 && kv.first != v[1]) continue;
        const std::string& n = kv.first; bool stays = false;   // a key there is a sound, not a pitch
        for (const char* k : {"drums", "kick", "pzd", "pzdrums", "vxkit", "snps", "zclap", "zhat", "zsnare", "ztom"}) stays = stays || n == k;
        for (int s = 0; s < 2; s++) {
            const auto key = run(n, 0, 0, nullptr, s), a = run(n, 0, 0, lift.c_str(), s), b = run(n, 0, 1, nullptr, s);
            const bool own = n == "cortex" || n == "keybd" || n == "emit" || n == "pno" || n == "meldo";
            const double to = own ? alike(tones(a), tones(b)) : alike(a, b), was = own ? alike(tones(a), tones(key)) : alike(a, key); char t[160];
            std::snprintf(t, sizeof t, "%-8s%s  as the next key %.4f, as before %.4f%s", n.c_str(), s ? " legato" : "       ", to, was, stays ? "  (stays)" : "");
            ok(stays ? was > .9999 : to > .95 || (to > was + .3), t);
        }
    }
    // Keys is four instruments in one, and Electrum holds up to four
    if (c < 2) for (const auto& [n, js] : {std::pair<const char*, const char*>{"keybd", "{\"kind\":\"organ\"}"}, {"keybd", "{\"kind\":\"epiano\"}"}, {"keybd", "{\"kind\":\"clav\"}"}, {"keybd", "{\"kind\":\"tape\"}"},
             {"etrum", "{\"way\":\"layer\",\"melt\":0,\"a\":{\"preset\":\"venom\"},\"b\":{\"preset\":\"venom\"},\"c\":{\"preset\":\"venom\"},\"d\":{\"preset\":\"venom\"},\"alev\":-36,\"blev\":-36,\"clev\":-36}"}}) {
        const auto key = run(n, 0, 0, nullptr, false, js), a = run(n, 0, 0, lift.c_str(), false, js), b = run(n, 0, 1, nullptr, false, js);
        const double to = alike(tones(a), tones(b)), was = alike(tones(a), tones(key)); char t[400];
        std::snprintf(t, sizeof t, "%s %.24s  as the next key %.4f, as before %.4f", n, js, to, was); ok(to > .9 && to > was + .1, t);
    }
    std::printf("%s\n", bad ? "FAIL" : "PASS"); return bad ? 1 : 0;
#endif
    return 0;
}
