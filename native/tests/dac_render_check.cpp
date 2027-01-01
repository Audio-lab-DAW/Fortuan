// SPDX-FileCopyrightText: 2027 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Compare the same mixer scene at 352.8 kHz and at 44.1 kHz with Reference upsampling.
#include "../dsp/al_hqsrc.h"
#include "../engine/mix/scene_load.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int kBaseRate = 44100;
constexpr int kDacRate = 352800;
constexpr int kSeconds = 3;
constexpr double kDropPeak = 1e-6;   // -120 dBFS peak, with 1.0 = full scale
using Stereo = std::array<std::vector<float>, 2>;

// Two short note tracks exercise the built-in instruments, a filter and an echo. The first notes start
// after silence and the last notes leave room for the effects to ring out. All note boundaries land on
// whole samples at 44.1 kHz.
constexpr char kScene[] = R"json({
  "bpm": 120,
  "quantum": 128,
  "master": 0.6,
  "nodes": [
    {"id": "bass", "kind": "midi", "inst": {"preset": "psyb"},
     "vol": 0.5, "pan": -0.3, "fx": [{"type": "filter", "p": {"freq": 1600, "q": 2}}],
     "clips": [{"s": 0, "l": 4, "notes": [
       {"p": 36, "s": 0.5, "l": 0.5, "v": 0.8},
       {"p": 36, "s": 2, "l": 0.5, "v": 0.7}
     ]}]},
    {"id": "acid", "kind": "midi", "inst": {"preset": "acid"},
     "vol": 0.4, "pan": 0.35,
     "fx": [{"type": "delay", "p": {"sync": "1/8", "feedback": 15, "mix": 20}}],
     "clips": [{"s": 0, "l": 4, "notes": [
       {"p": 60, "s": 1, "l": 0.5, "v": 0.8},
       {"p": 60, "s": 2.5, "l": 0.5, "v": 0.7}
     ]}]}
  ],
  "inputs": {"@master": [{"from": "bass"}, {"from": "acid"}]}
})json";

bool render(const al::SceneDoc& scene, int rate, Stereo& out, std::string& err) {
    al::BusGraph graph;
    al::SceneOpts opts;
    opts.sr = rate;
    opts.seed = "dac-render";
    size_t sceneFrames = 0;
    if (!al::loadScene(scene, graph, sceneFrames, {}, err, opts)) return false;
    if (graph.sr != rate) {
        err = "the graph did not use the requested render rate";
        return false;
    }

    // As in the engine's bounce, remove the graph's declared latency in frames at its own rate.
    const size_t lead = graph.sourceDelay();
    const size_t frames = kSeconds * rate;
    for (auto& ch : out) ch.resize(frames + lead);
    graph.seek(0);
    graph.render(frames + lead, out[0].data(), out[1].data());
    for (auto& ch : out) {
        ch.erase(ch.begin(), ch.begin() + lead);
        double peak = 0;
        for (float sample : ch) {
            if (!std::isfinite(sample)) {
                err = "the render contains a non-finite sample";
                return false;
            }
            peak = std::max(peak, std::abs(static_cast<double>(sample)));
        }
        if (peak < 1e-4 || peak >= 1.0) {
            err = "the fixture produced a silent or full-scale channel";
            return false;
        }
    }
    return true;
}

int invalid(const std::string& err) {
    std::fprintf(stderr, "ERROR: DAC comparison: %s\n", err.c_str());
    return 2;
}

double dbfs(double amplitude) {
    return amplitude > 0 ? 20 * std::log10(amplitude) : -std::numeric_limits<double>::infinity();
}
}  // namespace

int main() {
    al::SceneDoc scene;
    auto head = std::make_shared<al::JValue>();
    std::string err;
    if (!al::parseJson(kScene, *head, err)) return invalid(err);
    for (const auto& node : (*head)["nodes"].a) scene.nodes.push_back(std::make_shared<al::JValue>(node));
    scene.head = std::move(head);

    Stereo base, again, direct;
    if (!render(scene, kBaseRate, base, err) || !render(scene, kBaseRate, again, err)) return invalid(err);
    if (base != again) return invalid("the 44.1 kHz repeat did not null");
    if (!render(scene, kDacRate, direct, err) || !render(scene, kDacRate, again, err)) return invalid(err);
    if (direct != again) return invalid("the 352.8 kHz repeat did not null");

    // The file converter compensates its linear-phase filter delay, so both buffers start at song time zero.
    al::dsp::HqConverter src(kBaseRate, kDacRate, al::dsp::HqPreset::reference);
    const size_t frames = src.frames(base[0].size());
    std::vector<float> upsampled(frames);
    double peak = 0, sumSquares = 0;
    for (size_t c = 0; c < base.size(); ++c) {
        if (direct[c].size() != frames) return invalid("the two renders have different lengths");
        if (!src.convert(base[c].data(), base[c].size(), 1, upsampled.data()))
            return invalid("upsampling did not finish");
        for (size_t i = 0; i < frames; ++i) {
            const double delta = static_cast<double>(direct[c][i]) - upsampled[i];
            if (!std::isfinite(delta)) return invalid("the comparison contains a non-finite sample");
            peak = std::max(peak, std::abs(delta));
            sumSquares += delta * delta;
        }
    }

    const bool drop = peak < kDropPeak;
    std::printf("%s: 352.8 kHz direct vs 44.1 kHz + 8x Reference, %zu stereo frames\n"
                "Residual: %.6f dBFS peak, %.6f dBFS RMS (drop threshold: peak < -120 dBFS)\n%s\n",
                drop ? "PASS" : "FAIL", frames, dbfs(peak), dbfs(std::sqrt(sumSquares / (frames * base.size()))),
                drop ? "Drop the idea." : "This fixture did not meet the drop criterion.");
    // Both measured verdicts are valid proof results. A failed measurement exits nonzero.
    return 0;
}
