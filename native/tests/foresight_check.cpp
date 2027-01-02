// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Foresight proof. Like alrestcheck, call the real device callback without opening a card.
// alforesightcheck checks audio and cache reuse without pacing.
// On a dedicated, idle machine, use a Release build with --check-load (about 25 minutes).
#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include "../engine/thalamus/engine.cpp"

namespace foresight {
using Clock = std::chrono::steady_clock;
constexpr int rate = 48000, block = 128, seconds = 240, phrase = 8;
constexpr int beatsPerSecond = 2, beatsPerBar = 4;
static_assert(rate % block == 0 && seconds % phrase == 0 && phrase * beatsPerSecond % beatsPerBar == 0);
constexpr int blocksPerSecond = rate / block;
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
    const bool paced = due != Clock::time_point{};
    for (int frame = 0; frame < rate; frame += block) {
        if (paced)
            std::this_thread::sleep_until(due + std::chrono::nanoseconds(frame * 1000000000LL / rate));
        const auto start = paced ? Clock::now() : Clock::time_point{};
        renderOne(frame, left, right);
        if (paced) work += Clock::now() - start;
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

struct Forecast {
    Song cached{};
    Profile profile{};
    int rendered = 0;

    void update(const Song& song, bool paced = false) {
        auto graph = std::make_unique<BusGraph>();
        size_t frames = 0;
        std::string error;
        if (!loadScene(scene(song), *graph, frames, {}, error)) throw std::runtime_error(error);
        if (frames != rate * seconds || graph->quantum != block || graph->sr != rate || graph->sourceDelay())
            throw std::runtime_error("unexpected render format or latency");
        graph->costsInit();  // include the per-track timing work done in playback
        rendered = 0;
        const auto start = Clock::now();
        for (size_t i = 0; i < song.size(); ++i) {
            if (song[i] == cached[i]) continue;
            const int first = int(i) * phrase;
            if (!i || song[i - 1] == cached[i - 1]) graph->seek(first * rate);
            for (int s = first; s < first + phrase; ++s) {
                const auto due = paced ? start + std::chrono::seconds(rendered / blocksPerSecond) : Clock::time_point{};
                profile[s] = measure([&](int f, float* l, float* r) {
                    graph->renderQuantum(s * rate + f, l, r);
                    ++rendered;
                }, due);
            }
        }
        cached = song;
    }
};

bool reusedOtherPhrases(const Profile& before, const Forecast& prediction, int edit) {
    if (prediction.rendered != phrase * blocksPerSecond) return false;
    for (int s = 0; s < seconds; ++s) {
        const bool edited = s / phrase == edit;
        const Reading& after = prediction.profile[s];
        if ((after.sound != before[s].sound) != edited) return false;
        if (!edited && after.percent != before[s].percent) return false;
    }
    return true;
}

// Fresh playback from frame zero, after the prediction is fixed.
Profile playback(const Song& song, bool paced = false) {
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
        const auto due = paced ? start + std::chrono::seconds(s) : Clock::time_point{};
        actual[s] = measure([](int, float* l, float* r) {
            float* out[] = {l, r};
            render(nullptr, out, 2, block);
        }, due);
    }
    if (E.playFrame.load() != seconds * rate || E.nonFinite.load()) throw std::runtime_error("invalid playback");
    E.playing = false;  // leave the transport stopped for the next fresh scene
    return actual;
}

bool checkAudio(const Song& song, const Song& editedSong, int edit, bool checkTiming) {
    Forecast prediction;
    prediction.update(song);
    if (prediction.rendered != seconds * blocksPerSecond) throw std::runtime_error("incomplete first scan");
    const Profile before = prediction.profile;

    const auto start = Clock::now();
    prediction.update(editedSong);
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    const bool changed = reusedOtherPhrases(before, prediction, edit);
    printf("%s recheck at %d s: %d blocks rendered, %d reused\n", changed ? "PASS" : "FAIL",
           edit * phrase, prediction.rendered, seconds * blocksPerSecond - prediction.rendered);
    const bool fastEnough = !checkTiming || elapsed < 10;
    if (checkTiming) printf("%s recheck %.6f s (<10 s)\n", fastEnough ? "PASS" : "FAIL", elapsed);
    fflush(stdout);

    const Profile actual = playback(editedSong);
    int matched = 0;
    for (int s = 0; s < seconds; ++s) matched += prediction.profile[s].sound == actual[s].sound;
    printf("%s cached audio matches full playback in %d/%d seconds\n", matched == seconds ? "PASS" : "FAIL", matched, seconds);
    return changed && fastEnough && matched == seconds;
}

constexpr int trials = 3;
struct Peak { int second = 0; double percent = 0; };

// Find the peak after taking the median at each second, so one slow callback
// in one trial cannot take over the peak or move it to another phrase.
Peak medianPeak(const std::array<Profile, trials>& runs) {
    Peak peak;
    for (int s = 0; s < seconds; ++s) {
        std::array<double, trials> load;
        for (int i = 0; i < trials; ++i) load[i] = runs[i][s].percent;
        std::sort(load.begin(), load.end());
        if (load[trials / 2] > peak.percent) peak = {s, load[trials / 2]};
    }
    return peak;
}

constexpr bool samePeakPhrase(int predicted, int observed) {
    return predicted / phrase == observed / phrase;
}
static_assert(samePeakPhrase(phrase, 2 * phrase - 1));
static_assert(!samePeakPhrase(phrase - 1, phrase));

void checkMedianPeak() {
    std::array<Profile, trials> runs{};
    runs[1][phrase].percent = 4;
    runs[2][phrase].percent = 6;
    runs[0][phrase - 1].percent = 100;
    const Peak peak = medianPeak(runs);
    if (peak.second != phrase || peak.percent != 4) throw std::runtime_error("load outlier moved the peak");
}

bool checkLoad(const Song& song, const Song& editedSong, int edit) {
    checkMedianPeak();
    std::array<Profile, trials> forecasts, playbacks;
    for (int i = 0; i < trials; ++i) {
        printf("Load trial %d/%d\n", i + 1, trials);
        fflush(stdout);
        // Both paths use this thread and the same block cadence on an idle machine.
        Forecast prediction;
        prediction.update(song, true);
        if (prediction.rendered != seconds * blocksPerSecond) throw std::runtime_error("incomplete first scan");
        const Profile before = prediction.profile;
        prediction.update(editedSong, true);
        if (!reusedOtherPhrases(before, prediction, edit)) throw std::runtime_error("timed forecast failed cache reuse");
        forecasts[i] = prediction.profile;
        playbacks[i] = playback(editedSong, true);
    }
    const Peak predicted = medianPeak(forecasts), observed = medianPeak(playbacks);
    if (!(observed.percent > 0 && predicted.percent > 0)) throw std::runtime_error("missing load measurement");
    const double error = std::abs(predicted.percent - observed.percent) / observed.percent;
    const bool accurate = error <= 0.20;
    const bool samePhrase = samePeakPhrase(predicted.second, observed.second);
    printf("%s predicted peak %.3f%% at %d s, playback peak %.3f%% at %d s, relative error %.3f%% (<=20%%)\n",
           accurate ? "PASS" : "FAIL", predicted.percent, predicted.second, observed.percent, observed.second, 100 * error);
    printf("%s peak phrase: predicted %d, observed %d\n", samePhrase ? "PASS" : "FAIL",
           predicted.second / phrase + 1, observed.second / phrase + 1);
    return accurate && samePhrase;
}

int run(bool checkTiming) {
    checkNonFinite();
    Song song;
    for (size_t i = 0; i < song.size(); ++i) song[i] = 2 + i % 3;
    const int edit = int(song.size() / 2);
    Song editedSong = song;
    editedSong[edit] = 16;
    if (!checkAudio(song, editedSong, edit, checkTiming)) return 1;
    return (!checkTiming || checkLoad(song, editedSong, edit)) ? 0 : 1;
}
}  // namespace foresight

int main(int argc, char** argv) {
    const bool checkTiming = argc == 2 && std::string_view(argv[1]) == "--check-load";
    if (argc != 1 && !checkTiming) {
        fprintf(stderr, "Usage: alforesightcheck [--check-load]\n");
        return 2;
    }
    int result = 1;
    try { result = foresight::run(checkTiming); }
    catch (const std::exception& e) { printf("FAIL %s\n", e.what()); }
    printf("%s Foresight\n", result == 0 ? "PASS" : "FAIL");
    fflush(stdout);
    std::_Exit(result);  // as in alrestcheck, the engine was never started on a card
}
