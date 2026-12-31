// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Ableton Link over the real network code: this program plays a song through libthalamus on the null device, and a second Link of its
// own stands for another program on the same computer. Needs multicast on some interface (loopback is enough); without it says so, and passes.
//   allinknet <scene.json>
#include <ableton/LinkAudio.hpp>
#include "thalamus.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <thread>

static int bad = 0;
static void check(bool ok, const char* what, double v = 0) { bad += !ok; printf("%s %s  %.3f\n", ok ? "ok  " : "FAIL", what, v); fflush(stdout); }
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static bool until(int ms, const std::function<bool()>& f) { for (int i = 0; i < ms / 10; i++) { if (f()) return true; nap(10); } return f(); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    thal::setSink([](const std::string&) {}, [] {}); thal::init(argv[0]); thal::start();
    check(thal::openOutput("", 48000, 128).rfind("\"ok\":true", 0) == 0, "the output opens"); check(thal::loadProject(argv[1]).rfind("\"ok\":true", 0) == 0, "the song loads"); thal::latencyRefresh();
    const auto t0 = std::chrono::steady_clock::now(); const double bpm = 60 * 48000 / 24000.0;
    ableton::LinkAudio other(97, "Another program"); other.enableStartStopSync(true); other.enable(true); nap(1200);   // the older session stays
    thal::LinkWant w; w.on = w.startStop = true; w.bpm = bpm; thal::linkSet(w);
    if (!until(6000, [&] { return thal::linkNow().peers == 1 && other.numPeers() == 1; })) { printf("no multicast here: skipped\n"); thal::shutdown(); return 0; }
    check(true, "they find each other, seconds", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    check(until(2000, [&] { return std::fabs(thal::linkNow().bpm - 97) < 0.001; }), "who comes takes the tempo that is there", thal::linkNow().bpm);
    { auto s = other.captureAppSessionState(); s.setTempo(bpm, other.clock().micros()); other.commitAppSessionState(s); }
    check(until(2000, [&] { return std::fabs(thal::linkNow().bpm - bpm) < 0.001; }), "the other's tempo comes", thal::linkNow().bpm);
    // how far the song that is heard is from the other's beat, in ms
    auto off = [&] {
        const auto now = std::chrono::steady_clock::now(); const auto us = other.clock().micros();
        const double b = thal::heardBeat(std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count()), o = other.captureAppSessionState().phaseAtTime(us, 4);
        double d = std::fmod(b - o, 4); if (d < 0) d += 4; if (d >= 2) d -= 4; return std::isnan(b) ? 1e9 : d * 60000 / bpm;
    };
    auto usual = [&] { std::vector<double> v; for (int i = 0; i < 60; i++) { v.push_back(off()); nap(23); } std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    thal::play(0);
    check(until(500, [&] { return other.captureAppSessionState().isPlaying(); }), "Play reaches the other"); nap(2600);
    double m = usual(); check(std::fabs(m) < 3, "the song is on the other's beat, ms off", m);
    thal::play(9.6); nap(900); m = usual(); check(std::fabs(m) < 3, "after a jump as well", m);
    { auto s = other.captureAppSessionState(); s.setIsPlaying(false, other.clock().micros()); other.commitAppSessionState(s); }
    check(until(1000, [&] { return !thal::linkNow().playing; }), "Stop from the other comes"); thal::stop(); nap(300);
    { auto s = other.captureAppSessionState(); s.setIsPlaying(true, other.clock().micros()); other.commitAppSessionState(s); }
    check(until(1000, [&] { return thal::linkNow().playing; }), "Play from the other comes"); thal::linkJoinStart(); thal::play(0); nap(2600);
    m = usual(); check(std::fabs(m) < 3, "and is joined on the beat", m);
    w.on = false; thal::linkSet(w); check(until(3000, [&] { return other.numPeers() == 0; }), "off: the other is alone again");
    thal::stop(); nap(50); thal::shutdown(); printf("%s\n", bad ? "FAILED" : "all ok"); return bad ? 1 : 0;
}
