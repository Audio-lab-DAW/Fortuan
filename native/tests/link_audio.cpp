// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Link Audio over the real network code (mix/np_link_audio.h): Fortuan's engine on the null device and a second program in this process that
// listens to Fortuan and plays to it. What is asked: does a sound of the other's half beat arrive in the middle between two of the song's
// beats, in what Fortuan plays and in what it records. Without multicast it says so, and passes.
//   allinkaudio <a link-*.json of allinkcheck> <folder>
// The other program gets a library of its own: Ableton's keeps its receive buffer in a static, which two of them in one process would share
#define ableton ableton_other
#include <ableton/LinkAudio.hpp>
#include "thalamus.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <thread>

static int bad = 0;
static void check(bool ok, const char* what, double v = 0) { bad += !ok; printf("%s %s  %.3f\n", ok ? "ok  " : "FAIL", what, v); fflush(stdout); }
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static bool until(int ms, const std::function<bool()>& f) { for (int i = 0; i < ms / 10; i++) { if (f()) return true; nap(10); } return f(); }
static std::mutex sayM; static std::string said;   // the last answer of a command
static std::string cmd(const std::string& c) { { std::lock_guard<std::mutex> g(sayM); said.clear(); } thal::command(c); until(3000, [] { std::lock_guard<std::mutex> g(sayM); return !said.empty(); }); std::lock_guard<std::mutex> g(sayM); const std::string r = said; if (r.find("\"ok\":true") == std::string::npos) printf("     %s\n     %s\n", c.c_str(), r.c_str()); return r; }
static const double BPM = 120, TONE = 0.5;

// what a channel of Fortuan's sends, as onsets: the beat of every sound after 60 ms of quiet. sharp: only what changes fast, the tone and not the drum
struct Ear {
    std::mutex m; std::vector<double> hits, sharp; double quiet = 0, calm = 0; float was = 0; float top = 0; uint64_t bufs = 0, skipped = 0, last = 0; double rate = 0;
    void put(const int16_t* s, int ch, int n, double sr, double beat, uint64_t count) {
        std::lock_guard<std::mutex> g(m); if (bufs++ && count != last + 1) skipped++;
        last = count; rate = sr;
        for (int i = 0; i < n; i++) { const float a = std::abs(s[i * ch]) / 32768.f; top = std::max(top, a); if (a > 0.03f) { if (quiet > 0.06) hits.push_back(beat + i / sr * BPM / 60); quiet = 0; } else quiet += 1 / sr;
            const float x = s[i * ch] / 32768.f; if (std::fabs(x - was) > 0.03f) { if (calm > 0.06) sharp.push_back(beat + i / sr * BPM / 60); calm = 0; } else calm += 1 / sr; was = x; }
    }
    void clear() { std::lock_guard<std::mutex> g(m); hits.clear(); sharp.clear(); top = 0; skipped = 0; }
    // the hits near `at` of a beat: their mean and spread in ms from there
    int nearTo(double at, double& mean, double& spread) {
        std::lock_guard<std::mutex> g(m); std::vector<double> v; for (double h : at == 0 ? hits : sharp) { double d = std::fmod(h - at + 1000, 1); if (d > 0.5) d -= 1; if (std::fabs(d) < 0.2) v.push_back(d * 60000 / BPM); }
        mean = 0; for (double x : v) mean += x / std::max<size_t>(1, v.size());
        spread = 0; for (double x : v) spread = std::max(spread, std::fabs(x - mean));
        return (int)v.size();
    }
};

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string dir = argv[2]; std::string song; { std::ifstream f(argv[1]); song.assign(std::istreambuf_iterator<char>(f), {}); }
    const size_t at = song.find("\"nodes\":["); song.insert(at + 9, "{\"id\":\"net\",\"kind\":\"audio\",\"vol\":0.8,\"pan\":0,\"aclips\":[]},");
    const std::string out = "\"@master\":["; const size_t to = song.find(out); if (to == std::string::npos) return 2;
    song.insert(to + out.size(), "{\"from\":\"net\"},");
    const std::string p = dir + "/link-audio.json"; { std::ofstream f(p); f << song; }
    thal::setSink([](const std::string& l) { std::lock_guard<std::mutex> g(sayM); if (l.rfind("{\"re\":", 0) == 0) said = l; }, [] {}); thal::init(argv[0]); thal::start();
    check(thal::openOutput("", 48000, 256).rfind("\"ok\":true", 0) == 0, "the output opens"); check(thal::loadProject(p).rfind("\"ok\":true", 0) == 0, "the song loads"); thal::latencyRefresh();
    ableton::LinkAudio other(BPM, "Another program"); other.enable(true); other.enableLinkAudio(true); nap(300);
    thal::LinkWant w; w.on = true; w.bpm = BPM; thal::linkSet(w);
    if (!until(6000, [&] { return thal::linkNow().peers == 1 && other.numPeers() == 1; })) { printf("no multicast here: skipped\n"); thal::shutdown(); return 0; }
    nap(300); check(other.channels().empty() && thal::linkChannels().empty(), "sound is off until it is asked for");

    // ---- Fortuan sends
    thal::LinkSound s; s.on = s.mix = true; s.tracks = {{"one", "Kick"}}; thal::linkSound(s);
    check(until(4000, [&] { return other.channels().size() == 2; }), "the other sees Main and the track", (double)other.channels().size());
    Ear mix, one; std::unique_ptr<ableton::LinkAudioSource> hearMix, hearOne;
    auto hear = [&](const std::string& name, Ear& e) {
        for (auto& c : other.channels()) if (c.name == name && c.peerName == "Fortuan") return std::make_unique<ableton::LinkAudioSource>(other, c.id, [&](ableton::LinkAudioSource::BufferHandle b) {
            const auto st = other.captureAppSessionState(); if (const auto q = b.info.beginBeats(st, 4)) e.put(b.samples, (int)b.info.numChannels, (int)b.info.numFrames, b.info.sampleRate, *q, b.info.count); });
        return std::unique_ptr<ableton::LinkAudioSource>();
    };
    hearMix = hear("Main", mix); hearOne = hear("Kick", one); check(hearMix && hearOne, "by their names");
    thal::play(0); nap(2500); mix.clear(); one.clear(); nap(6000);
    double m0, sp, m1, sp1; int n = mix.nearTo(0, m0, sp); check(n >= 11 && std::fabs(m0) < 5 && sp < 0.3, "the mix arrives on the beat, ms", m0); check(sp < 0.3, "evenly", sp); check(mix.skipped == 0, "nothing is lost", (double)mix.skipped);
    n = one.nearTo(0, m1, sp1); check(n >= 2 && n <= 4 && std::fabs(m1) < 5, "the track alone: only the first beat of each bar", n); check(one.top > 0.1 && mix.top > 0.1, "at its level", one.top);

    // ---- Fortuan listens: the other plays a short tone on every half beat, at 44.1 kHz, in blocks of its own
    std::atomic<bool> run{true}; std::thread play([&] {
        ableton::LinkAudioSink sink(other, "Drums", 4096); const double sr = 44100; const int B = 512; double next = (double)other.clock().micros().count();
        while (run) {
            const double now = (double)other.clock().micros().count(); if (now < next) { std::this_thread::sleep_for(std::chrono::microseconds((int64_t)(next - now))); }
            const auto st = other.captureAudioSessionState(); const double heard = next + 12000, b0 = st.beatAtTime(std::chrono::microseconds((int64_t)heard), 4);   // its speakers are 12 ms away
            { ableton::LinkAudioSink::BufferHandle b(sink); if (b) {
                for (int i = 0; i < B; i++) { const double b1 = b0 + i / sr * BPM / 60, f = b1 - TONE - std::floor(b1 - TONE), t = f * 60 / BPM; b.samples[2 * i] = b.samples[2 * i + 1] = (int16_t)(t < 0.02 ? 26000 * std::cos(2 * 3.14159265 * 1000 * t) * (1 - t / 0.02) : 0); }
                b.commit(st, b0, 4, B, 2, (uint32_t)sr); } }
            next += B / sr * 1e6;
        }
    });
    check(until(4000, [&] { return thal::linkChannels().size() == 1; }), "Fortuan sees the other's channel"); { const auto c = thal::linkChannels(); check(c.size() == 1 && c[0].name == "Drums" && c[0].peer == "Another program", "with both names"); }
    s.from = {{"Another program", "Drums"}}; s.tracks = {{"one", "Kick"}, {"net", "Theirs"}}; thal::linkSound(s);
    until(4000, [&] { return other.channels().size() == 3; }); Ear theirs; auto hearTheirs = hear("Theirs", theirs); check(hearTheirs != nullptr, "a track that listens can be sent on");
    const std::string in = cmd("{\"cmd\":\"monitor\",\"uid\":\"link\",\"tracks\":\"[{\\\"id\\\":\\\"net\\\",\\\"ch\\\":[0,1],\\\"mode\\\":\\\"in\\\"}]\"}");
    check(in.find("\"ok\":true") != std::string::npos, "the input opens and a track listens");
    nap(3500); const double wait = thal::linkNow().behindMs; check(wait > 5 && wait < 150, "the song waits for it, ms", wait);
    mix.clear(); nap(8000); check(thal::linkNow().behindMs < 200, "and no longer than it has to", thal::linkNow().behindMs);
    n = mix.nearTo(0, m1, sp1); check(n >= 14 && std::fabs(m1 - m0) < 1, "the song is still on the beat, ms", m1); printf("     %d sounds, %.2f ms spread, held %d, %.2f ms off, %d slips, %d jumps\n", n, sp1, thal::linkNow().held, thal::linkNow().offMs, (int)thal::linkNow().slips, (int)thal::linkNow().jumps);
    n = mix.nearTo(0.5, m1, sp1); check(n >= 14, "every tone of the other is in the mix", n); check(std::fabs(m1) < 1.5, "in time with the song, ms off", m1); check(sp1 < 1, "evenly", sp1);
    // ---- and records
    thal::stop(); nap(300); const std::string r0 = cmd("{\"cmd\":\"record\",\"uid\":\"link\",\"dir\":\"" + dir + "\",\"tracks\":\"[{\\\"id\\\":\\\"net\\\",\\\"ch\\\":[0,1]}]\"}"); check(r0.find("\"ok\":true") != std::string::npos, "it records");
    thal::play(0); nap(6000); thal::stop(); nap(100); const std::string r = cmd("{\"cmd\":\"record\",\"off\":true}");
    { const size_t a = r.find("\"path\":\""), b = r.find("\"beat\":"); double worst = 1e9; int got = 0;
      if (a != std::string::npos && b != std::string::npos) {
        std::ifstream f(r.substr(a + 8, r.find('"', a + 8) - a - 8), std::ios::binary); std::vector<char> d((std::istreambuf_iterator<char>(f)), {}); const double beat = std::atof(r.c_str() + b + 7); worst = 0;
        const float* x = (const float*)(d.data() + 44); double quiet = 0;
        for (size_t i = 0; i + 1 < (d.size() - 44) / 8; i++) { if (std::fabs(x[2 * i]) > 0.1f) { if (quiet > 0.06) { const double h = beat + i / 48000.0 * BPM / 60, e = (h - 0.5 - std::round(h - 0.5)) * 60000 / BPM; worst = std::max(worst, std::fabs(e)); got++; } quiet = 0; } else quiet += 1 / 48000.0; }
      }
      check(got >= 5, "the take has the tones", got); check(worst < 1.5, "where they belong in the song, ms off at most", worst); }
    // ---- the other goes away, and everything off again
    run = false; play.join(); check(until(4000, [&] { return thal::linkChannels().empty(); }), "the other stops: its channel is gone"); nap(200); mix.clear(); nap(2500); n = mix.nearTo(0.5, m1, sp1); check(n == 0, "and silence from it", n);
    cmd("{\"cmd\":\"monitor\",\"tracks\":\"[]\"}"); check(until(1000, [&] { return thal::linkNow().behindMs == 0; }), "nobody listens: the song waits for nothing");
    thal::linkSound({}); check(until(4000, [&] { return other.channels().empty(); }), "off: nothing is offered");
    hearMix.reset(); hearOne.reset(); hearTheirs.reset(); thal::stop(); nap(50); thal::shutdown(); printf("%s\n", bad ? "FAILED" : "all ok"); return bad ? 1 : 0;
}
