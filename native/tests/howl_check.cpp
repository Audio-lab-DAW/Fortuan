// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "../engine/mix/howl_guard.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

using namespace al::howl;

static void check(bool good, const char* message) {
    if (!good) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

class Rig {
public:
    explicit Rig(double sampleRate) : rate(sampleRate), delay(static_cast<size_t>(std::lround(rate * (6. / hz)))) {}
    static constexpr double hz = 1125;
    const double rate;
    float loopGain = 1.08f;
    std::vector<Event> events;
    int windowsAnalyzed = 0, probeWindows = 0;
    Detector detector;
    Notch notch;
    void excite() { seedAt = frame; }

    // A resonant acoustic path, propagation delay, mic, Fortuan monitor,
    // speaker, then back through the same acoustic path. The synth is mixed
    // beside the monitor after its notch.
    void run(double seconds, float songLevel, float voiceLevel, bool monitored, bool returning, bool swellSong = false,
             double songDbPerSecond = 0) {
        const double w = 2 * pi * hz / rate, alpha = std::sin(w) / 24;
        const double b = alpha / (1 + alpha), a1 = -2 * std::cos(w) / (1 + alpha), a2 = (1 - alpha) / (1 + alpha);
        for (int q = 0; q < int(seconds * rate / quantum); ++q) {
            for (int i = 0; i < quantum; ++i, ++frame) {
                const double t = frame / rate;
                const double phase = 2 * pi * (218 * t + .17 * std::sin(2 * pi * 5 * t));
                // Vibrato, strong harmonics and a rising sung-note envelope.
                const float voice = voiceLevel * std::min(1., t) *
                    (std::sin(phase) + .55 * std::sin(2 * phase) + .25 * std::sin(3 * phase));
                const float seed = frame - seedAt < rate / 4 ? .00002 * std::sin(w * frame) : 0.;
                const int k = frame % delay.size();
                const double acoustic = returning ? delay[k] * loopGain + seed : 0;
                const double band = b * acoustic + z1;
                z1 = z2 - a1 * band; z2 = -b * acoustic - a2 * band;
                const float mic = static_cast<float>(band) + voice;
                const double songEnvelope = songDbPerSecond > 0 ? std::min(1., .05 * std::pow(10., songDbPerSecond * t / 20)) :
                    monitored && !swellSong ? 1. : std::min(1., t);
                const float synth = songLevel * songEnvelope * std::sin(w * frame);
                dry[i * inputs + 2] = mic;
                const float speaker = (monitored ? notch.tick(mic) : 0.f) + synth;
                delay[k] = std::clamp(speaker, -.3f, .3f);
                out[i] = delay[k];
            }
            feed.push(1, 1u << 2, rate, dry.data(), last.data(), last.data(), quantum, lastProbing);
            last = out;
            lastProbing = monitored && detector.monitorSetting().db == probeDb;
            feed.pop([&](const Window& f) {
                ++windowsAnalyzed;
                if (f.probing) ++probeWindows;
                detector.run(f, {}, [&](Event e) { events.push_back(e); });
                notch.set(detector.monitorSetting(), rate);
            });
        }
    }

private:
    static constexpr int quantum = 128;
    int frame = 0, seedAt = 0;
    double z1 = 0, z2 = 0;
    std::vector<float> delay;
    std::array<float, quantum * inputs> dry{};
    std::array<float, quantum> out{}, last{};
    Feed feed;
    bool lastProbing = false;
};

static void loop(double rate) {
    auto rig = std::make_unique<Rig>(rate);
    rig->run(2.5, 0, 0, true, true);
    check(rig->events.size() >= 2, "growing closed-loop howl was missed");
    const auto warn = rig->events[0], cut = rig->events[1];
    check(warn.action == Action::Warn && warn.cut.db == 0, "the warning must precede any cut");
    check(cut.action == Action::Cut && cut.cut.db == -6, "first cut must be -6 dB");
    check(cut.cut.input == 2 && std::abs(cut.cut.hz - Rig::hz) < 4, "wrong input or frequency");
    rig->run(4, 0, 0, true, false);
    check(std::any_of(rig->events.begin(), rig->events.end(), [](const Event& e) { return e.action == Action::Release; }),
          "quiet monitor never released");
    check(rig->detector.setting().db == 0, "notch depth did not return to zero");
    rig->excite();
    bool returned = false;
    for (int i = 0; i < 20 && !returned; ++i) {
        rig->run(.1, 0, 0, true, true);
        returned = rig->events.back().action == Action::Return;
    }
    check(returned, "a returning howl did not restore the notch");
    rig->run(1.8, 0, 0, true, false);
    check(rig->detector.setting().db < 0, "a returning howl must hold the cut longer");
}

static void notes() {
    auto rig = std::make_unique<Rig>(48000);
    rig->run(4, .08f, 0, false, false);
    check(rig->windowsAnalyzed > 0, "the instrument-only test must exercise the detector");
    check(rig->events.empty(), "an instrument alone must never trigger a cut");

    rig = std::make_unique<Rig>(48000);
    rig->loopGain = .65f;
    rig->run(4, .08f, 0, true, true);
    check(rig->events.empty(), "stable synth spill into a live mic triggered the guard");

    rig = std::make_unique<Rig>(48000);
    rig->run(4, 0, .08f, true, false);
    check(rig->events.empty(), "a held sung note triggered the guard");

    rig = std::make_unique<Rig>(48000);
    rig->loopGain = .65f;  // sound from the speakers is audible in the vocal mic, but the loop is stable
    rig->run(4, .14f, .003f, true, true, true);
    check(rig->detector.setting().db == 0 &&
          std::none_of(rig->events.begin(), rig->events.end(), [](const Event& e) { return e.cut.db < 0; }),
          "a swelling synth bleeding into an open vocal mic triggered a cut");
}

// Short synthetic notes heard on a mic and on its monitor. The speaker
// copy is coherent and delayed, just as it would be in a real monitor path.
template<class Sample>
static void monitoredNote(double rate, Sample sample, const char* message, bool expectProbe = false) {
    Detector detector;
    Notch monitor;
    bool probed = false;
    auto f = std::make_unique<Window>();
    f->rate = rate;
    f->size = rate > 64000 ? 8192 : 4096;
    f->mask = 1u;
    for (int step = 0; step < 32; ++step) {
        const auto setting = detector.monitorSetting();
        monitor.set(setting, rate);
        f->probing = setting.db == probeDb;
        probed |= f->probing;
        for (int i = 0; i < f->size; ++i) {
            const double t = (step * f->size + i) / rate;
            f->samples[0][i] = sample(t);
            f->samples[inputs][i] = monitor.tick(sample(t - .004));
            f->samples[inputs + 1][i] = .7f * f->samples[inputs][i];
        }
        detector.run(*f, {}, [&](Event e) { check(e.cut.db == 0, message); });
    }
    if (expectProbe) check(probed, "the crescendo must reach the monitor test");
}

static void swellingNotes(double rate) {
    const auto swell = [](double t) { return std::clamp(t / 1.2, 0., 1.); };
    monitoredNote(rate, [&](double t) {
        const double phase = 2 * pi * 661.2 * t + .17 * std::sin(2 * pi * 4.7 * t);
        return .12 * swell(t) * (std::sin(phase) + .08 * std::sin(2 * phase) + .035 * std::sin(3 * phase));
    }, "a flute crescendo triggered a cut");
    monitoredNote(rate, [&](double t) {
        return .16 * swell(t) * std::sin(2 * pi * 706.4 * t);
    }, "a swelling sine lead triggered a cut");
    monitoredNote(rate, [&](double t) {
        if (t <= 0) return 0.;
        const double phase = 2 * pi * 440 * t;
        const double tine = .65 * std::exp(-t / .22) * std::sin(2 * pi * 7.01 * 440 * t);
        return .20 * swell(t) * std::exp(-t / 2) * std::sin(phase + tine);
    }, "a Rhodes note under a volume swell triggered a cut");
    monitoredNote(rate, [&](double t) {
        const double phase = 2 * pi * 231.7 * t + .02 * std::sin(2 * pi * 6 * t);
        const double breath = .95 + .05 * std::cos(2 * pi * 2.5 * t);
        return .16 * swell(t) * breath * (std::sin(phase) + .12 * std::sin(2 * phase) + .06 * std::sin(3 * phase));
    }, "a tuned vocal swelling on a soft vowel triggered a cut");

    // Constant dB per second is exponential amplitude growth. Exercise
    // independent mic sound and a synth heard through a stable acoustic loop.
    for (double dbPerSecond : {6., 12., 24.}) {
        monitoredNote(rate, [&](double t) {
            const double level = std::min(.16, .01 * std::pow(10., dbPerSecond * t / 20));
            const double phase = 2 * pi * 661.2 * t;
            return level * (std::sin(phase) + .08 * std::sin(2 * phase));
        }, "a dB-linear vocal crescendo triggered a cut", true);

        auto rig = std::make_unique<Rig>(rate);
        rig->loopGain = .65f;
        rig->run(4, .14f, 0, true, true, true, dbPerSecond);
        check(rig->probeWindows > 0, "exponential synth spill must reach the monitor test");
        check(std::none_of(rig->events.begin(), rig->events.end(), [](const Event& e) { return e.cut.db < 0; }),
              "exponential synth spill into a stable loop triggered a cut");
    }
}

static void frequencyFloor() {
    for (double hz : {110., 119., 119.9, 119.99, 120., 120.1, 123.}) {
        Detector detector;
        auto f = std::make_unique<Window>();
        f->rate = 48000; f->size = 4096; f->mask = 1u;
        int warnings = 0, cuts = 0;
        for (int step = 0; step < 12; ++step) {
            f->probing = detector.monitorSetting().db == probeDb;
            for (int i = 0; i < f->size; ++i) {
                const double t = (step * f->size + i) / f->rate;
                const double phase = 2 * pi * hz * t;
                const double gain = f->probing ? .001 : .005 * std::exp(3.2 * t);
                f->samples[0][i] = gain * std::sin(phase);
                f->samples[inputs][i] = f->samples[inputs + 1][i] = gain * std::sin(phase + .5);
            }
            detector.run(*f, {}, [&](Event e) {
                if (e.action == Action::Warn) ++warnings;
                if (e.action == Action::Cut) ++cuts;
            });
        }
        if (hz < 120) check(warnings == 0 && cuts == 0, "a tone below 120 Hz was detected");
        else check(warnings == 1 && cuts == 1, "a growing tone at or above 120 Hz was missed");
    }
}

static void continuedGrowth(bool matched) {
    Detector detector;
    auto f = std::make_unique<Window>();
    f->rate = 48000; f->size = 4096; f->mask = 1u;
    int deepest = 0, cuts = 0;
    for (int step = 0; step < 28; ++step) {
        f->probing = detector.monitorSetting().db == probeDb;
        const double gain = f->probing ? .0005 : std::min(.7, .001 * std::pow(1.31, step));
        for (int i = 0; i < f->size; ++i) {
            const double phase = 2 * pi * Rig::hz * (step * f->size + i) / f->rate;
            f->samples[0][i] = static_cast<float>(gain * std::sin(phase));
            f->samples[inputs][i] = f->samples[inputs + 1][i] =
                static_cast<float>(gain * std::sin(phase + (matched ? .5 : step * 2.4)));
        }
        detector.run(*f, {}, [&](Event e) {
            if (e.action == Action::Cut || e.action == Action::Deepen) ++cuts;
            deepest = std::min(deepest, e.cut.db);
        });
    }
    if (matched) check(deepest == -18 && cuts == 5, "a persistent howl must deepen in steps and stop at -18 dB");
    else check(cuts == 0, "an incoherent input and speaker tone must never cut");
}

static void plateauAndNoisyGrowth(bool plateau) {
    Detector detector;
    auto f = std::make_unique<Window>();
    f->rate = 48000; f->size = 4096; f->mask = 1u;
    int warnings = 0, cuts = 0;
    for (int step = 0; step < (plateau ? 12 : 42) && !cuts; ++step) {
        f->probing = detector.monitorSetting().db == probeDb;
        const double jitter = (step % 2 ? .018 : -.018) - (step == 10 ? .22 : 0);
        const double envelope = plateau ? 1 + .3 * std::min(step, 2) : std::exp((.03922 * step + jitter) / 2);
        const double gain = f->probing ? .001 : .01 * envelope;
        const double harmonic = plateau && step >= 3 && !f->probing ? .22 : 0;
        for (int i = 0; i < f->size; ++i) {
            const double phase = 2 * pi * Rig::hz * (step * f->size + i) / f->rate;
            f->samples[0][i] = gain * (std::sin(phase) - harmonic * std::sin(3 * phase));
            f->samples[inputs][i] = f->samples[inputs + 1][i] = gain * std::sin(phase + .5);
        }
        detector.run(*f, {}, [&](Event e) {
            if (e.action == Action::Warn) ++warnings;
            if (e.action == Action::Cut) {
                check(f->probing, "a cut must follow an applied monitor test");
                ++cuts;
            }
        });
    }
    check(warnings == 1 && cuts == 1, plateau ? "a warned howl that levelled off was missed" :
          "slow growth with jitter and an outlier was missed");
}

static void droppedWindow() {
    constexpr int size = 4096;
    auto feed = std::make_unique<Feed>();
    auto dry = std::make_unique<std::array<float, size * inputs>>();
    std::array<float, size> speaker{};
    Detector detector;
    int warnings = 0, cuts = 0;
    const auto push = [&](int step) {
        const bool probing = detector.monitorSetting().db == probeDb;
        const double gain = probing ? .001 : .01 * std::pow(1.35, step);
        for (int i = 0; i < size; ++i) {
            const double phase = 2 * pi * Rig::hz * (step * size + i) / 48000;
            (*dry)[i * inputs] = static_cast<float>(gain * std::sin(phase));
            speaker[i] = static_cast<float>(gain * std::sin(phase + .5));
        }
        feed->push(1, 1u, 48000, dry->data(), speaker.data(), speaker.data(), size, probing);
    };
    const auto drain = [&] {
        while (feed->pop([&](const Window& f) {
            detector.run(f, {}, [&](Event e) {
                if (e.action == Action::Warn) ++warnings;
                if (e.action == Action::Cut) ++cuts;
            });
        })) {}
    };
    for (int step = 0; step < 4; ++step) push(step);  // the fourth window cannot fit
    drain();
    check(warnings == 1, "the first three contiguous windows must warn");
    for (int step = 4; step < 7; ++step) push(step);
    drain();
    check(warnings == 2 && cuts == 0, "a dropped window must break confirmation");
    for (int step = 7; step < 10; ++step) push(step);
    drain();
    check(cuts == 0 && detector.monitorSetting().db == probeDb, "fresh contiguous windows must start a monitor test");
    push(10);
    drain();
    check(cuts == 0, "one low window must not confirm a cut");
    push(11);
    drain();
    check(cuts == 1, "fresh contiguous windows and a mic response must confirm a cut");
}

static void newToneAfterRelease() {
    Detector detector;
    auto f = std::make_unique<Window>();
    f->rate = 48000;
    f->size = 4096;
    f->mask = 1u;
    std::vector<Event> events;
    const auto run = [&](double hz, float gain, int step) {
        f->probing = detector.monitorSetting().db == probeDb;
        if (f->probing) gain = .001f;
        for (int i = 0; i < f->size; ++i) {
            const double phase = 2 * pi * hz * (step * f->size + i) / f->rate;
            f->samples[0][i] = gain * std::sin(phase);
            f->samples[inputs][i] = f->samples[inputs + 1][i] = gain * std::sin(phase + .5);
        }
        detector.run(*f, {}, [&](Event e) { events.push_back(e); });
    };
    for (int step = 0; step < 8; ++step) run(Rig::hz, .01 * std::pow(1.35, step), step);
    check(detector.setting().db < 0, "the first tone must cut");
    for (int step = 0; step < 19; ++step) run(Rig::hz, 0, step);
    check(detector.setting().db == 0 && detector.setting().hz > 0, "the first tone must still be eligible to return");
    events.clear();
    for (int step = 0; step < 8; ++step) run(Rig::hz, .08f, step);
    check(events.empty(), "a steady note at a released frequency must not restore the notch");
    for (int step = 0; step < 8; ++step) run(1500, .01 * std::pow(1.35, step), step);
    check(events.size() == 2 && events[0].action == Action::Warn && events[1].action == Action::Cut &&
          std::abs(events[1].cut.hz - 1500) < 4, "a different tone must warn and cut while the first can still return");
}

static void notch() {
    Notch filter;
    filter.set({1200, 0, -6}, 48000);
    double at = 0, beside = 0;
    for (int i = 0; i < 48000; ++i) {
        const double phase = 2 * pi * i / 48000;
        const float y = filter.tick(std::sin(1200 * phase) + std::sin(1800 * phase));
        if (i >= 24000) { at += y * std::sin(1200 * phase); beside += y * std::sin(1800 * phase); }
    }
    check(std::abs(at / 12000 - std::pow(10., -.3)) < .01, "centre attenuation differs from -6 dB");
    check(std::abs(beside / 12000 - 1) < .01, "the notch attenuated a nearby note");
}

static void peakCeiling() {
    PeakCeiling ceiling;
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    float left[] = {.25f, 4.f, -.25f, nan, 0.f};
    float right[] = {-.25f, -2.f, -8.f, .25f, inf};
    ceiling.process(left, right, 5, 48000, true);
    check(left[0] == .25f && right[0] == -.25f, "a quiet stereo frame must pass untouched");
    check(left[1] == PeakCeiling::level && right[1] == -.5f * left[1], "the first peak must be limited with linked gain");
    check(right[2] == -PeakCeiling::level && left[2] == right[2] / 32, "the ceiling must also catch negative peaks");
    check(left[3] == 0 && std::isfinite(right[3]) && right[4] == 0, "non-finite output must become silence");
    const float afterPeak = right[3];
    check(afterPeak < .05f, "gain must recover gradually after a peak");
    for (int i = 0; i < 48000; ++i) {
        left[0] = right[0] = .25f;
        ceiling.process(left, right, 1, 48000, true);
    }
    check(left[0] == .25f && right[0] == .25f, "the ceiling must recover to unity");

    left[0] = 4;
    ceiling.process(left, right, 1, 48000, true);
    left[0] = right[0] = .25f;
    ceiling.process(left, right, 1, 96000, true);
    check(left[0] == .25f && right[0] == .25f, "a new sample rate must reset ceiling gain");
    left[0] = 4;
    ceiling.process(left, right, 1, 96000, true);
    left[0] = -2; right[0] = 2;
    ceiling.process(left, right, 1, 96000, false);
    check(left[0] == -right[0] && right[0] > PeakCeiling::level / 2 && right[0] < .252f,
          "bypassing the ceiling must start a linked gain ramp");
    for (int i = 0; i < 96000; ++i) {
        const float was = right[0];
        left[0] = -2; right[0] = 2;
        ceiling.process(left, right, 1, 96000, false);
        check(left[0] == -right[0] && right[0] >= was && right[0] - was < .001f,
              "bypass gain must rise smoothly to unity in both channels");
        if (i == 5758) check(std::abs(right[0] - (2 - (2 - PeakCeiling::level / 2) / std::exp(1.))) < .001,
                            "bypass release must follow the sample rate");
    }
    check(left[0] == -2 && right[0] == 2, "the ceiling must eventually bypass");
    left[0] = right[0] = .25f;
    ceiling.process(left, right, 1, 96000, true);
    check(left[0] == .25f && right[0] == .25f, "re-enabled ceiling kept stale gain");
}

int main() {
    loop(48000);
    loop(96000);
    notes();
    swellingNotes(48000);
    swellingNotes(96000);
    frequencyFloor();
    continuedGrowth(true);
    continuedGrowth(false);
    plateauAndNoisyGrowth(true);
    plateauAndNoisyGrowth(false);
    droppedWindow();
    newToneAfterRelease();
    notch();
    peakCeiling();
    std::puts("Howl guard: closed loops, swelling notes, synth bleed, 120 Hz floor, notch and output ceiling passed");
}
