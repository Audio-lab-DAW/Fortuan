// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Foresight proof. Like alrestcheck, call the real device callback without opening a card.
// Run alforesightcheck in Release on an idle machine. Playback takes four minutes.
#include <array>
#include <future>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include "../engine/thalamus/engine.cpp"

namespace foresight {
using Clock = std::chrono::steady_clock;
constexpr int rate = 48000, block = 128, seconds = 240, phrase = 8;
constexpr int beatsPerSecond = 2, beatsPerBar = 4;
static_assert(rate % block == 0 && seconds % phrase == 0 && phrase * beatsPerSecond % beatsPerBar == 0);
using Song = std::array<int, seconds / phrase>;  // voices in each four-bar chord part at 120 BPM

std::shared_ptr<JValue> json(const std::string& text) {
    auto v = std::make_shared<JValue>();
    std::string error;
    if (!parseJson(text, *v, error)) throw std::runtime_error(error);
    return v;
}

// Dry Analog voices. Each bar leaves 250 ms for the 50 ms release (analog.cpp).
// No held notes, delay lines or effects cross a phrase boundary. The full playback
// below checks that seeking to a changed phrase really gives the same samples.
SceneDoc scene(const Song& song) {
    SceneDoc d;
    std::ostringstream head;
    head << R"({"sr":)" << rate << R"(,"quantum":)" << block << R"(,"bpm":)" << 60 * beatsPerSecond
         << R"(,"frames":)" << seconds * rate << R"(,"master":0.5,"inputs":{"@master":[{"from":"bass"},{"from":"keys"},{"from":"pad"}]}})";
    d.head = json(head.str());
    constexpr int roots[] = {36, 41, 43, 39};
    constexpr int intervals[] = {0, 3, 7, 10, 12, 15, 19, 22, 24, 27, 31, 34, 36, 39, 43, 46};
    for (std::string id : {"bass", "keys", "pad"}) {
        std::ostringstream track;
        track << R"({"id":")" << id << R"(","kind":"inst","vol":0.08,"inst":{"preset":"analog","r":0.01,"wave":")"
              << (id == "pad" ? "triangle" : "saw") << R"("},"clips":[{"s":0,"l":)" << seconds * beatsPerSecond << R"(,"notes":[)";
        for (int beat = 0; beat < seconds * beatsPerSecond; beat += beatsPerBar) {
            const int voices = id == "bass" ? 1 : song[beat / (phrase * beatsPerSecond)];
            if (voices < 1 || voices > int(std::size(intervals))) throw std::runtime_error("invalid chord size");
            for (int i = 0; i < voices; ++i) {
                const int pitch = roots[beat / beatsPerBar % 4] + intervals[i] + (id == "keys" ? 12 : 0);
                if (beat || i) track << ',';
                track << R"({"s":)" << beat << R"(,"l":3.5,"p":)" << pitch << R"(,"v":0.6})";
            }
        }
        track << "]}]}";
        d.nodes.push_back(json(track.str()));
    }
    return d;
}

// CpuMeter reads engineLoad once a second. Sum only time spent rendering the
// 375 blocks due in that second, excluding sleep and the test's audio checks.
struct Reading {
    double percent = 0;
    std::array<uint64_t, 2> sound{};
};
using Profile = std::array<Reading, seconds>;

template<class Render>
Reading measure(Render renderOne, Clock::time_point due = {}) {
    float left[block], right[block];
    al::seal::Taker seal;
    seal.reset(rate);
    Clock::duration work{};
    for (int frame = 0; frame < rate; frame += block) {
        if (due != Clock::time_point{})
            std::this_thread::sleep_until(due + std::chrono::nanoseconds(frame * 1000000000LL / rate));
        const auto start = Clock::now();
        renderOne(frame, left, right);
        work += Clock::now() - start;
        // The seal maps non-finite samples to zero, so reject them before hashing.
        for (int i = 0; i < block; ++i) {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                throw std::runtime_error("non-finite sample");
        }
        seal.take(left, right, block);
    }
    const auto& point = seal.finish();
    if (!(point.energy() > 0) || !std::isfinite(point.energy())) throw std::runtime_error("invalid or silent second");
    return {100 * std::chrono::duration<double>(work).count(), {point.h[0], point.h[1]}};
}

void checkNonFinite() {
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        for (bool rightChannel : {false, true}) {
            try {
                measure([=](int frame, float* left, float* right) {
                    std::fill_n(left, block, 0.125f);
                    std::fill_n(right, block, 0.f);
                    left[0] = 0.f;
                    if (frame == block) (rightChannel ? right : left)[0] = bad;
                });
            } catch (const std::runtime_error&) {
                continue;
            }
            throw std::runtime_error("accepted a non-finite sample");
        }
    }
}

int peak(const Profile& p) {
    return int(std::max_element(p.begin(), p.end(), [](const Reading& a, const Reading& b) {
        return a.percent < b.percent;
    }) - p.begin());
}

struct Forecast {
    Song cached{};
    Profile profile{};
    int rendered = 0;

    int update(const Song& song) {
        return std::async(std::launch::async, [&] {
            al::aj::lowPriority();  // same as a background bounce
            auto graph = std::make_unique<BusGraph>();
            size_t frames = 0;
            std::string error;
            if (!loadScene(scene(song), *graph, frames, {}, error)) throw std::runtime_error(error);
            if (frames != rate * seconds || graph->quantum != block || graph->sr != rate || graph->sourceDelay())
                throw std::runtime_error("unexpected render format or latency");
            graph->costsInit();  // include the per-track timing work done in playback
            rendered = 0;
            for (size_t i = 0; i < song.size(); ++i) {
                if (song[i] == cached[i]) continue;
                const int first = int(i) * phrase;
                if (!i || song[i - 1] == cached[i - 1]) graph->seek(first * rate);
                for (int s = first; s < first + phrase; ++s) {
                    profile[s] = measure([&](int f, float* l, float* r) {
                        graph->renderQuantum(s * rate + f, l, r);
                    });
                    ++rendered;
                }
            }
            cached = song;
            return peak(profile);
        }).get();
    }
};

// Fresh playback from frame zero, at the device cadence, after the prediction is fixed.
Profile playback(const Song& song) {
    auto require = [](const std::string& reply) {
        if (reply.compare(0, 9, "\"ok\":true")) throw std::runtime_error(reply);
    };
    thal::setSink([](const std::string&) {}, [] {});
    E.rate = rate;
    SincTable::get();
    require(thal::applyScene(scene(song), true));
    require(playAt(0, 0));
    Profile actual;
    const auto start = Clock::now();
    for (int s = 0; s < seconds; ++s) {
        actual[s] = measure([](int, float* l, float* r) {
            float* out[] = {l, r};
            render(nullptr, out, 2, block);
        }, start + std::chrono::seconds(s));
    }
    if (E.playFrame.load() != seconds * rate || E.nonFinite.load()) throw std::runtime_error("invalid playback");
    return actual;
}

int run() {
    checkNonFinite();
    Song song;
    for (size_t i = 0; i < song.size(); ++i) song[i] = 2 + i % 3;
    Forecast prediction;
    const int initial = prediction.update(song);
    const int edit = int(song.size() / 2);
    const Profile before = prediction.profile;
    if (prediction.rendered != seconds) throw std::runtime_error("incomplete first scan");
    printf("Foresight: %d s, %d Hz, %d frames/block, initial peak %.3f%%\n", seconds, rate, block, prediction.profile[initial].percent);

    const auto start = Clock::now();
    song[edit] = 16;
    const int predicted = prediction.update(song);
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    const double estimate = prediction.profile[predicted].percent;
    bool changed = prediction.rendered == phrase;
    for (int s = 0; s < seconds; ++s) {
        const bool edited = s / phrase == edit;
        const Reading& now = prediction.profile[s];
        if ((now.sound != before[s].sound) != edited) changed = false;
        if (!edited && now.percent != before[s].percent) changed = false;
    }
    const bool rechecked = changed && elapsed < 10;
    printf("%s recheck %.6f s (<10 s), edit at %d s, %d s rendered, %d s reused, predicted peak %.3f%% at %d s\n",
           rechecked ? "PASS" : "FAIL", elapsed, edit * phrase, prediction.rendered, seconds - prediction.rendered, estimate, predicted);
    fflush(stdout);

    const Profile actual = playback(song);
    const int observed = peak(actual);
    const double real = actual[observed].percent;
    if (!(real > 0 && estimate > 0)) throw std::runtime_error("missing load measurement");
    const double error = std::abs(estimate - real) / real;
    int matched = 0;
    for (int s = 0; s < seconds; ++s) matched += prediction.profile[s].sound == actual[s].sound;
    const bool accurate = error <= 0.20;
    printf("%s playback peak %.3f%% at %d s, relative error %.3f%% (<=20%%)\n", accurate ? "PASS" : "FAIL", real, observed, 100 * error);
    printf("%s cached audio matches full playback in %d/%d seconds\n", matched == seconds ? "PASS" : "FAIL", matched, seconds);
    return rechecked && accurate && matched == seconds ? 0 : 1;
}
}  // namespace foresight

int main() {
    int result = 1;
    try { result = foresight::run(); }
    catch (const std::exception& e) { printf("FAIL %s\n", e.what()); }
    printf("%s Foresight\n", result == 0 ? "PASS" : "FAIL");
    fflush(stdout);
    std::_Exit(result);  // as in alrestcheck, the engine was never started on a card
}
