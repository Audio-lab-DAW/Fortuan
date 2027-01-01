// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "../engine/mix/np_speaker_eq.h"
#include "../engine/mix/np_room.h"
#include <cstdio>

int main() {
    using namespace al;
    constexpr double rate = 16000, pi = room::kPi;
    int failures = 0;
    auto check = [&](bool ok, const char* message) {
        std::printf("%s %s\n", ok ? "ok" : "FAIL", message);
        failures += !ok;
    };

    room::Plan probe;
    probe.seconds = 2;
    probe.speakers = 1;
    const auto sent = probe.sound(rate, 0, 0.1);
    auto measure = [&](double peak) {
        auto heard = sent;
        auto roomPeak = dsp::Biquad::bell(peak, 1, 14, rate);
        for (auto& sample : heard) sample = (float)roomPeak.run(sample);
        return room::measure(heard, rate, probe);
    };
    const auto small = measure(125), big = measure(850);
    const auto low = np::fitSpeaker(small, rate), mid = np::fitSpeaker(big, rate);
    check(np::speakerCoherent(small) && np::speakerCoherent(big), "the microphone hears the timed probe through two different responses");
    check(room::detail::bellsDb(low, 125) < -1 && room::detail::bellsDb(mid, 850) < -1 &&
          room::detail::bellsDb(low, 125) < room::detail::bellsDb(mid, 125) &&
          room::detail::bellsDb(mid, 850) < room::detail::bellsDb(low, 850), "each speaker gets its own peak cut");
    for (const auto& bells : {low, mid}) {
        double total = 0;
        bool bounded = !bells.empty() && bells.size() <= 6;
        for (const auto& b : bells) { bounded = bounded && b.db < 0 && b.db >= -3; total -= b.db; }
        check(bounded && total <= 6.001, "only small cuts, with a combined cap");
    }
    auto withoutReference = sent;
    const size_t endTick = (size_t)std::lround(probe.tick2() * rate);
    std::fill(withoutReference.begin() + endTick, withoutReference.end(), 0.f);
    check(!np::speakerCoherent(room::measure(withoutReference, rate, probe)), "a sweep without the repeated reference holds the curve");

    np::RoomSweep sweep;
    constexpr double micRate = 8000, delayMs = 80;
    constexpr int stride = 6;
    const size_t delay = (size_t)(micRate * delayMs / 1000);
    sweep.arm(stride * micRate, micRate, 0, 0.1, probe, false);
    float quiet = 0;
    const float* silence = &quiet;
    sweep.in(&silence, 1, 1);
    std::vector<float> played((size_t)std::lround(probe.length() * micRate) * stride);
    float* output = played.data();
    sweep.out(&output, 1, (int)played.size());
    std::vector<float> captured(played.size() / stride);
    for (size_t i = delay; i < captured.size(); ++i) captured[i] = played[(i - delay) * stride];
    const float* microphone = captured.data();
    sweep.in(&microphone, 1, (int)captured.size());
    sweep.disarm();
    const auto mixedRate = sweep.measure();
    check(sweep.done() && np::speakerCoherent(mixedRate) && std::fabs(mixedRate.tickLateMs - delayMs) < 1,
          "an 8 kHz microphone matches the probe from a 48 kHz output at the right delay");

    using Eq = np::SpeakerEq<3>;
    Eq eq;
    Eq::Plan plan;
    plan.layout = 2;
    plan.rate = rate;
    plan.cuts = true;
    plan.out[1].owner = 1;
    plan.out[1].revision = 1;
    plan.out[1].count = 1;
    plan.out[1].bell[0] = dsp::Biquad::trueBell(400, 1, -3, rate);
    eq.publish(plan);
    constexpr int blockSize = 400;
    std::array<std::array<float, blockSize>, 3> buffer;
    auto row = [&](int c) { return buffer[(size_t)c].data(); };
    auto play = [&](int block, double hz, bool bypass = false, double sr = 16000, uint64_t version = 2) {
        for (size_t j = 0; j < buffer[0].size(); ++j) {
            const float sample = (float)(0.2 * std::sin(2 * pi * hz * (block * blockSize + j) / sr));
            buffer[0][j] = sample;
            buffer[1][j] = sample;
            buffer[2][j] = 0;
        }
        eq.process(row, blockSize, sr, version, bypass, 0.9f);
    };
    const auto energy = [&](size_t c) {
        double sum = 0;
        for (float v : buffer[c]) sum += (double)v * v;
        return sum;
    };
    play(0, 400);
    check(std::fabs(buffer[1][1] - buffer[0][1]) < 0.0001, "a new cut fades in");
    for (int i = 1; i < 30; ++i) play(i, 400);
    check(std::fabs(energy(1) / energy(0) - std::pow(10.0, -0.3)) < 0.02 &&
          energy(2) == 0, "processing changes only the intended physical output");
    play(30, 400, true);
    check(buffer[0] == buffer[1], "the recording bypass is sample-identical");
    play(31, 400, false, 48000);
    check(buffer[0] == buffer[1], "a rate mismatch bypasses coefficients for the old rate");
    play(32, 400, false, rate, 4);
    check(buffer[0] == buffer[1], "an obsolete layout bypasses the old output mapping");

    plan.cuts = false;
    plan.out[1] = {};
    plan.from = 1;
    plan.to = 2;
    plan.hz = 100;
    plan.low = dsp::Biquad::lowpass(100, 0.70710678, rate);
    eq.publish(plan);
    for (int i = 0; i < 30; ++i) play(i, 40);
    bool conserved = true;
    for (size_t i = 0; i < buffer[0].size(); ++i)
        conserved = conserved && std::fabs(buffer[0][i] - buffer[1][i] - buffer[2][i]) < 1e-6;
    check(conserved && energy(2) > 0.18 * energy(0), "bass is moved to the larger output without duplicating it");
    for (int i = 0; i < 30; ++i) play(i, 1000);
    check(energy(2) < 0.001 * energy(0), "the larger speaker receives bass only");
    plan.from = plan.to = -1;
    plan.hz = 0;
    eq.publish(plan);
    for (int i = 0; i < 30; ++i) play(i, 40);
    check(buffer[0] == buffer[1] && energy(2) == 0, "clearing the transfer restores the dry outputs");
    return failures != 0;
}
