// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Play live notes into the real engine callback and count them at the instrument.
#include "../engine/thalamus/engine.cpp"
#include <array>

namespace {
constexpr int quantum = 128;
constexpr int notesPerBatch = 100;
constexpr int totalNotes = 1'000'000;
constexpr int pitches = 128;
const std::array<std::string, 2> tracks = {"left", "right"};

struct NoteProbe : al::inst::Instrument {
    std::array<int, pitches> ons{}, offs{};
    std::array<bool, pitches> held{};

    const std::vector<al::inst::ParamInfo>& params() const override {
        static const std::vector<al::inst::ParamInfo> none;
        return none;
    }
    void onNoteOn(int pitch, double) override { ++ons.at(pitch); held.at(pitch) = true; }
    void onNoteOff(int pitch) override { ++offs.at(pitch); held.at(pitch) = false; }
    void onAllOff() override { held.fill(false); }
    void renderSpan(float* left, float* right, int frames) override {
        std::fill_n(left, frames, 0.f);
        std::fill_n(right, frames, 0.f);
    }
};

struct Counts {
    int lostOn = 0, lostOff = 0, extraOn = 0, extraOff = 0;
    int wentSilent = 0, stillHeld = 0;

    void check(NoteProbe& probe, int pitch, bool expectedOn, bool expectedOff, bool expectedHeld) {
        const int onDiff = probe.ons[pitch] - expectedOn;
        const int offDiff = probe.offs[pitch] - expectedOff;
        lostOn += std::max(0, -onDiff);
        lostOff += std::max(0, -offDiff);
        extraOn += std::max(0, onDiff);
        extraOff += std::max(0, offDiff);
        wentSilent += expectedHeld && !probe.held[pitch];
        stillHeld += !expectedHeld && probe.held[pitch];
        probe.ons[pitch] = probe.offs[pitch] = 0;
    }
};
}  // namespace

int main() {
    thal::setSink([](const std::string&) {}, [] {});
    E.rate = 48000;
    SincTable::get();
    al::inst::instrumentRegistry()["million-notes-probe"] = [] { return std::make_unique<NoteProbe>(); };

    auto head = std::make_shared<al::JValue>();
    std::string error;
    if (!al::parseJson(R"({"sr":48000,"quantum":128,"bpm":120,"masterFx":[],
        "inputs":{"@master":[{"from":"left"},{"from":"right"}]}})", *head, error)) {
        std::fprintf(stderr, "FAIL scene: %s\n", error.c_str());
        return 1;
    }
    al::SceneDoc scene{head, {}, {}};
    for (const auto& track : tracks) {
        auto node = std::make_shared<al::JValue>();
        if (!al::parseJson("{\"id\":\"" + track + "\",\"kind\":\"inst\","
                           "\"inst\":{\"preset\":\"million-notes-probe\"},\"clips\":[]}", *node, error)) {
            std::fprintf(stderr, "FAIL track %s: %s\n", track.c_str(), error.c_str());
            return 1;
        }
        scene.nodes.push_back(node);
    }
    const std::string loaded = thal::applyScene(scene, true);
    if (loaded.compare(0, 9, "\"ok\":true") != 0 || !E.graph) {
        std::fprintf(stderr, "FAIL load: %s\n", loaded.c_str());
        return 1;
    }
    std::array<NoteProbe*, tracks.size()> probes{};
    for (size_t t = 0; t < tracks.size(); ++t) {
        const int node = E.graph->find(tracks[t]);
        if (node >= 0) probes[t] = dynamic_cast<NoteProbe*>(E.graph->nodes[node].inst.get());
        if (!probes[t]) {
            std::fprintf(stderr, "FAIL missing instrument on %s\n", tracks[t].c_str());
            return 1;
        }
    }

    Counts counts;
    float left[quantum], right[quantum];
    float* output[] = {left, right};
    // Each phase is due at the next callback. Using the scheduled live API keeps
    // note delivery deterministic even when CI pauses between callbacks.
    const int64_t due = steadyNs() - 1'000'000'000;
    for (int batch = 0; batch < totalNotes / notesPerBatch; ++batch) {
        // The tracks share pitches. Release one track per callback and verify that
        // the other still holds its own keys. Alternate which track releases first.
        std::array<int, tracks.size()> releasePhase{};
        for (size_t t = 0; t < tracks.size(); ++t)
            releasePhase[t] = 1 + (batch + static_cast<int>(t)) % static_cast<int>(tracks.size());
        for (int phase = 0; phase <= static_cast<int>(tracks.size()); ++phase) {
            const bool strike = phase == 0;
            const auto kind = strike ? thal::Live::On : thal::Live::Off;
            for (size_t t = 0; t < tracks.size(); ++t) {
                if (!strike && phase != releasePhase[t]) continue;
                const int firstPitch = (batch + 37 * static_cast<int>(t)) % pitches;
                for (int key = 0; key < notesPerBatch / 2; ++key)
                    thal::live(tracks[t], kind, (firstPitch + key) % pitches, strike ? 0.75f : 0.f, 0, due);
            }
            render(nullptr, output, 2, quantum);
            for (size_t t = 0; t < tracks.size(); ++t) {
                const int firstPitch = (batch + 37 * static_cast<int>(t)) % pitches;
                for (int pitch = 0; pitch < pitches; ++pitch) {
                    const int key = (pitch - firstPitch + pitches) % pitches;
                    const bool played = key < notesPerBatch / 2;
                    counts.check(*probes[t], pitch, played && strike, played && phase == releasePhase[t],
                                 played && phase < releasePhase[t]);
                }
            }
        }
    }
    render(nullptr, output, 2, quantum);
    for (auto* probe : probes)
        for (int pitch = 0; pitch < pitches; ++pitch)
            counts.check(*probe, pitch, false, false, false);

    const bool failed = counts.lostOn || counts.lostOff || counts.extraOn || counts.extraOff ||
                        counts.wentSilent || counts.stillHeld || E.liveHeldN != 0 || E.liveDropped != 0;
    std::printf("%s %d live notes: %d missing ons, %d missing offs, %d extra ons, %d extra offs, "
                "%d unexpectedly silent, %d unexpectedly held, %d held in engine at end, "
                "%llu dropped by engine\n",
                failed ? "FAIL" : "PASS", totalNotes, counts.lostOn, counts.lostOff,
                counts.extraOn, counts.extraOff, counts.wentSilent, counts.stillHeld, E.liveHeldN,
                static_cast<unsigned long long>(E.liveDropped.load()));
    std::fflush(stdout);
    std::_Exit(failed ? 1 : 0);
}
