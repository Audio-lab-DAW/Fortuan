// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Energy saver, "Engine rests when stopped" (engine/thalamus/parts/rest.inc, 27 Dec 2026). The engine itself is compiled into this
// program and its device callback is called by hand, one block after the other, so every run is the same to the sample:
//   - it rests five seconds after the last sound, only when asked, and its meters read silence then;
//   - each thing that wakes it does so in the same callback, and what is heard from there on is the same, bit for bit, as in a run
//     that never rested: Play, Play with a count-in, a jump, a key, a preview, the click;
//   - it never rests while the song plays, something is armed, listens, measures, is exported, sounds or shows.
//   alrestcheck [folder for its scene file]
#include <filesystem>
#include "../engine/thalamus/engine.cpp"

static int bad = 0, good = 0;
static void check(bool ok, const std::string& what, const std::string& more = "") {
    (ok ? good : bad)++; printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), more.empty() ? "" : "  ", more.c_str()); fflush(stdout);
}
static const int SR = 48000;
static std::string scenePath;
static void block(int n, std::vector<float>* out = nullptr) {
    static std::vector<float> L(8192), R(8192); float* o[2] = {L.data(), R.data()};
    render(nullptr, o, 2, n);
    if (out) for (int i = 0; i < n; i++) { out->push_back(L[i]); out->push_back(R[i]); }
}
static void run(double sec, int n, std::vector<float>* out = nullptr) { for (long k = 0, to = std::lround(sec * SR / n); k < to; k++) block(n, out); }
static void cmd(const std::string& l) { commandLine(l); }
static float loudest(const std::vector<float>& x) { float m = 0; for (float v : x) m = std::max(m, std::fabs(v)); return m; }

static void writeScene() {
    std::string notes; for (int i = 0; i < 16; i++) notes += (i ? "," : "") + std::string("{\"s\":") + std::to_string(i * 0.5) + ",\"l\":0.4,\"p\":" + std::to_string(45 + i * 5 % 24) + ",\"v\":0.9}";
    const std::string clip = "\"clips\":[{\"s\":0,\"l\":16,\"off\":0,\"notes\":[" + notes + "]}]";
    std::ofstream f(scenePath);
    f << "{\"sr\":48000,\"quantum\":128,\"bpm\":120,\"master\":0.8,\"masterFx\":[{\"type\":\"comp\",\"p\":{}}],\"nodes\":["
      << "{\"id\":\"kick\",\"kind\":\"inst\",\"vol\":0.6,\"pan\":0,\"inst\":{\"preset\":\"kick\"},\"clips\":[{\"s\":0,\"l\":16,\"off\":0,\"notes\":[{\"s\":0,\"l\":0.25,\"p\":36,\"v\":1},{\"s\":1,\"l\":0.25,\"p\":36,\"v\":1}]}]},"
      << "{\"id\":\"lead\",\"kind\":\"inst\",\"vol\":0.5,\"pan\":0.1,\"inst\":{\"preset\":\"acid\"}," << clip
      << ",\"fx\":[{\"type\":\"delay\",\"p\":{\"time\":0.25,\"feedback\":50,\"mix\":40,\"sync\":\"free\"}},{\"type\":\"reverb\",\"p\":{}}]}"
      << "],\"inputs\":{\"@master\":[{\"from\":\"kick\"},{\"from\":\"lead\"}]}}";
}
// the song loaded, played for a second, stopped; then `quiet` seconds of nothing
static void setup(bool rest, int n, double quiet) {
    RST.want = false; RST.now = false; RST.quiet = 0;
    const std::string r = loadProject(scenePath);
    if (r.compare(0, 9, "\"ok\":true") != 0) { printf("FAIL the scene loads: %s\n", r.c_str()); exit(1); }
    std::fill(std::begin(E.tbLastNote), std::end(E.tbLastNote), 0);
    RST.after = 5000; RST.want = rest;
    playAt(0, 0); run(1, n); stopNow(false); run(quiet, n);
}

// A deterministic stereo source on the same entry point as the Shapeshift Deck.
struct CheckPads : thal::LiveSource {
    struct Slice { int frames; int64_t ns, blockNs; } slices[32] = {};
    int calls = 0;
    int made = 0;
    bool on = true;
    float gain = 1.f;
    bool active() const override { return on; }
    static float sample(int i) { return (i % 16 + 1) / 64.f; }
    void mix(float* L, float* R, int n, double, int64_t ns) override {
        if (calls < 32) slices[calls++] = {n, ns, E.cbInNs.load()};
        for (int i = 0; i < n; ++i, ++made) {
            L[i] += sample(made) * gain; R[i] -= sample(made) * gain;
        }
    }
    bool sliceTimes(int frames) const {
        if (calls < 2) return false;
        int at = 0;
        for (int i = 0; i < calls; ++i) {
            const Slice& s = slices[i];
            if (s.blockNs != slices[0].blockNs || s.ns != s.blockNs + at * 1000000000LL / SR) return false;
            at += s.frames;
        }
        return at == frames;
    }
};

// Models an effect that can ring on silence until the performer releases it.
struct CheckPadTail : Processor {
    explicit CheckPadTail(double seconds) : tail(seconds) {}
    const double tail;
    bool ringing = true;
    int calls = 0;
    bool worklet() const override { return false; }
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return tail; }
    void flushTiny() override {}
    void process(const float*, const float*, float* L, float* R, int n) override {
        ++calls;
        std::fill_n(L, n, ringing ? .03f : 0.f);
        std::fill_n(R, n, ringing ? .03f : 0.f);
    }
};

static void checkPads(const std::string& folder) {
    auto pads = std::make_shared<CheckPads>();
    thal::liveSource(pads);
    const std::string scene = folder + "/pads-mix.json";
    const auto load = [&](const std::string& fx, bool hasTrack = false, bool toMaster = false) {
        {
            std::ofstream out(scene);
            out << "{\"sr\":48000,\"quantum\":128,\"bpm\":120,\"master\":0.5,\"masterFx\":[" << fx
                << "],\"nodes\":[";
            if (hasTrack) out << R"({"id":"song","kind":"audio","vol":1,"aclips":[{"file":"pads-song.wav"}]})";
            out << "],\"inputs\":{\"@master\":[";
            if (toMaster) out << R"({"from":"song"})";
            out << "]}}";
        }
        const bool ok = loadProject(scene).compare(0, 9, "\"ok\":true") == 0;
        check(ok, "loads pad mix scene");
        return ok;
    };
    load("");
    check(NPR.listen(0, 1, SR), "opens Mix Capture");
    std::vector<float> dry;
    const uint64_t meterStart = E.mrW.load();
    block(53, &dry);
    block(177, &dry);
    bool exact = dry.size() == 460;
    for (size_t i = 0; i < dry.size() / 2; ++i) {
        exact &= dry[i * 2] == CheckPads::sample((int)i) && dry[i * 2 + 1] == -CheckPads::sample((int)i);
    }
    check(exact && pads->made == 230, "pads are sample exact without master effects, including the first frame");
    check(E.mrW.load() == meterStart + 230 && E.mrL[meterStart & (Eng::MRN - 1)] == dry[0] &&
          E.mrR[(meterStart + 229) & (Eng::MRN - 1)] == dry.back(), "master meters receive the pads");

    const std::string wave = folder + "/live-mix.wav";
    Msg bounce; bounce.v["out"] = wave; bounce.v["n"] = "230";
    const std::string saved = retroCmd(bounce);
    Wav file; std::string error;
    check(saved.compare(0, 9, "\"ok\":true") == 0 && wavRead(wave, file, error) && file.data == dry,
          "Capture's live WAV is sample exact");

    load("{\"type\":\"comp\",\"p\":{\"look\":0,\"ratio\":1,\"makeup\":6}}");
    pads->made = 0;
    std::vector<float> wet;
    block(53, &wet);
    pads->calls = 0;
    block(177, &wet);
    check(pads->sliceTimes(177), "stopped pad slices take their time from the first frame of the callback");
    const double gain = std::pow(10., 6. / 20.);
    bool processed = wet.size() == dry.size();
    for (size_t i = 0; i < wet.size() && i < dry.size(); ++i)
        processed &= std::fabs(wet[i] - dry[i] * gain) < 1e-6;
    check(processed && pads->made == 230 && thal::padMasterDelayMs() == 0,
          "master gain reaches every pad sample across partial quanta without queue delay");

    check(retroCmd(bounce).compare(0, 9, "\"ok\":true") == 0 &&
          wavRead(wave, file, error) && file.data == wet, "the bounce includes the master effects");

    thal::padsThroughMix(false);
    const uint64_t before = NPR.written();
    std::vector<float> bypass;
    block(16, &bypass);
    check(bypass[0] == CheckPads::sample(230) && NPR.written() == before + 16 &&
          E.mrL[(E.mrW.load() - 16) & (Eng::MRN - 1)] == 0.f,
          "routing off restores dry pads after the master meter");
    thal::padsThroughMix(true);

    const char* lookAhead = R"({"type":"comp","p":{"look":10,"ratio":1,"makeup":0}})";
    load(lookAhead);
    pads->made = 0;
    std::vector<float> delayed;
    block(53, &delayed);
    const double reported = thal::padMasterDelayMs();
    pads->on = false;
    block(512, &delayed);
    const auto onset = std::find_if(delayed.begin(), delayed.end(), [](float x) { return x != 0.f; });
    check(reported == 10. && onset - delayed.begin() == 960,
          "10 ms master look-ahead is reported and adds only its own 480 frames");

    Wav song; song.sr = SR; song.ch = 2; song.data.resize(SR * 2);
    for (int i = 0; i < SR; ++i) song.data[i * 2] = song.data[i * 2 + 1] = i % 48 < 24 ? .6f : -.6f;
    check(wavWrite(folder + "/pads-song.wav", song), "writes a stereo project signal for the pads test");
    if (load(lookAhead, true, true)) {
        playAt(0, 0);
        block(1024);
        block(53);   // The next callback starts with 75 frames left in the current quantum.
        pads->on = true; pads->made = pads->calls = 0;
        std::vector<float> playing;
        block(768, &playing);
        check(pads->sliceTimes(768) && pads->slices[0].frames == 75,
              "playing pad slices use callback time, including the queued remainder");
        bool padDelayed = true, songHeard = false;
        for (int i = 0; i < 768; ++i) {
            const float l = playing[2 * i], r = playing[2 * i + 1];
            const float pad = i < 480 ? 0.f : CheckPads::sample(i - 480);
            padDelayed &= std::fabs((l - r) * .5f - pad) < 1e-6f;
            songHeard |= std::fabs(l + r) > .05f;
        }
        check(songHeard && padDelayed, "pads starting inside a playing quantum share the song's look-ahead");

        pads->on = false;
        block(512);   // Let the pads' own look-ahead drain before stopping the song.
        stopNow(false);
        block(240);   // Complete the transport fade and leave the master in its real stopped state.
        pads->on = true; pads->made = 0;
        std::vector<float> afterStop;
        block(700, &afterStop);
        bool clean = true;
        for (int i = 0; i < 700; ++i) {
            const float pad = i < 480 ? 0.f : CheckPads::sample(i - 480);
            clean &= std::fabs(afterStop[2 * i] - pad) < 1e-6f && std::fabs(afterStop[2 * i + 1] + pad) < 1e-6f;
        }
        check(clean, "the first pad after Stop does not play audio from the old song");
        pads->on = false;
    }

    const auto keyLevel = [&](bool keyed) {
        std::string fx = R"({"type":"comp","p":{"look":0,"ratio":10,"attack":1,"threshold":-20,"knee":0,"makeup":0)";
        if (keyed) fx += R"(,"sc":{"src":"song"})";
        if (!load(fx + "}}", true)) return 0.f;
        playAt(0, 0);
        run(.1, 128);
        block(53);
        pads->on = true; pads->made = 0; pads->gain = .125f;
        std::vector<float> output;
        block(205, &output);
        pads->on = false;
        stopNow(false);
        block(240);
        return loudest(output);
    };
    const float unkeyed = keyLevel(false), keyed = keyLevel(true);
    check(keyed > 0.f && keyed < unkeyed * .5f, "a project sidechain ducks the pads across partial master slices");

    for (double tail : {0., std::numeric_limits<double>::infinity()}) {
        if (!load(lookAhead)) break;
        auto effect = std::make_unique<CheckPadTail>(tail);
        CheckPadTail& probe = *effect;
        E.graph->masterChain->addMade("test-tail", JValue{}, std::move(effect));
        pads->on = true;
        block(128);
        pads->on = false;
        std::vector<float> ringing;
        block(1024, &ringing);
        check(loudest(ringing) > .01f && std::isinf(gPadTailSec), "an unbounded master tail keeps ringing after pads stop");
        probe.ringing = false;
        run(3.1, 512);
        const int calls = probe.calls;
        block(128);
        check(probe.calls == calls && gPadTailSec <= 0., "a quiet unbounded tail lets the master rest");
    }
    thal::liveSource(nullptr);
    NPR.set(0, SR);
}

int main(int argc, char** argv) {
    if (argc > 1) std::filesystem::create_directories(argv[1]);
    scenePath = std::string(argc > 1 ? argv[1] : ".") + "/rest-scene.json"; writeScene();
    thal::setSink([](const std::string&) {}, [] {});   // the answers are not read here
    E.rate = SR; SincTable::get();

    // ---- when
    setup(false, 128, 12); check(!RST.now, "not asked: it never rests");
    setup(true, 128, 4.8); check(!RST.now, "4.8 s after Stop it is awake");
    run(0.3, 128); check(RST.now, "5.1 s after Stop it rests");
    { std::vector<float> x; run(1, 128, &x); check(loudest(x) == 0 && RST.now, "resting is silence"); }
    { bool z = true; for (int i = 0; i < 2; i++) z = z && E.mt[i].pkL == 0 && E.mt[i].rmsR == 0 && E.mt[i].luM == -70; check(z, "the tracks' meters read silence"); }

    // ---- waking: the same sound from the same sample
    struct Cause { const char* name; std::function<void()> wake; bool sounds; };
    std::vector<float> ding(24000); for (size_t i = 0; i < ding.size(); i++) ding[i] = 0.3f * std::sin((float)i * 0.05f) * std::exp(-(float)i / 6000);
    const std::vector<Cause> C = {
        {"Play", [] { playAt(0, 0); }, true},
        {"Play with a count-in", [] { playAt(0, 500); }, true},
        {"Play from beat 3", [] { playAt(3, 0); }, true},
        {"a key", [] { cmd("{\"cmd\":\"live\",\"n\":\"lead\",\"t\":\"on\",\"p\":57,\"v\":0.9}"); }, true},
        {"a key through the library, no command", [] { Msg m; m.v["n"] = "lead"; m.v["t"] = "on"; m.v["p"] = "50"; m.v["v"] = "1"; queueLive(m); }, true},
        {"a preview", [&] { thal::previewPlay(ding, {}, 44100, 1.f); }, true},
        {"the test tone", [] { cmd("{\"cmd\":\"tone\",\"on\":true,\"type\":\"sine\",\"hz\":440,\"db\":-20}"); }, true},
    };
    auto after = [] { cmd("{\"cmd\":\"tone\",\"on\":false}"); cmd("{\"cmd\":\"stop\",\"hush\":true}"); run(1, 128); };
    for (int n : {128, 512, 100})
        for (const Cause& c : C) {
            std::vector<float> a, a2, b;
            setup(false, n, 9); c.wake(); run(2, n, &a); after();
            setup(false, n, 9); c.wake(); run(2, n, &a2); after();
            setup(true, n, 9); const bool was = RST.now; const uint64_t w0 = RST.wakes; c.wake(); block(n, &b); const bool first = !RST.now && RST.wakes == w0 + 1; run(2, n, &b); b.resize(a.size()); after();
            const bool same = a == b, steady = a == a2;
            size_t d = 0; while (d < a.size() && a[d] == b[d]) d++;
            check(was && first && steady && same && loudest(a) > 0.01f, std::string("woken by ") + c.name + ", " + std::to_string(n) + " samples a block: the same sound",
                  same ? "" : std::string("other from sample ") + std::to_string(d / 2) + (was ? "" : ", it did not rest") + (first ? "" : ", it did not wake at once") + (steady ? "" : ", two runs without rest differ as well"));
        }

    // ---- what else wakes it
    auto wakes = [&](const char* what, const std::function<void()>& f) {
        setup(true, 128, 6); const bool was = RST.now; f(); block(128); const bool up = !RST.now; run(5.2, 128);
        check(was && up && RST.now, std::string("woken by ") + what + ", and rests again after 5 s", !was ? "it did not rest" : !up ? "it slept on" : RST.now ? "" : "it stayed awake");
    };
    wakes("a knob", [] { cmd("{\"cmd\":\"params\",\"list\":\"[{\\\"n\\\":\\\"lead\\\",\\\"k\\\":\\\"vol\\\",\\\"v\\\":0.4}]\"}"); });
    check(E.graph->nodes[1].vol == 0.4f, "and the knob arrived");
    wakes("a value by the library", [] { thal::setValues("[{\"n\":\"lead\",\"k\":\"pan\",\"v\":-0.5}]"); });
    wakes("an edit", [] { SceneDoc d; std::string e; readScene(scenePath, d, e); thal::applyScene(d); });
    {   // reading does not
        setup(true, 128, 6); const bool was = RST.now;
        for (const char* q : {"status", "running", "lat", "caps", "meters", "listenstate", "cardstat"}) cmd("{\"cmd\":\"" + std::string(q) + "\"}");
        cmd("{\"cmd\":\"eqspec\",\"ids\":\"\"}"); block(128); check(was && RST.now, "questions about it leave it asleep");
    }

    // ---- when it must not
    auto never = [&](const char* what, const std::function<void()>& on, const std::function<void()>& off) {
        setup(true, 128, 6); const bool was = RST.now; on(); run(20, 128); const bool up = !RST.now; off(); run(0.1, 128); run(5.2, 128);
        check(was && up && RST.now, std::string("never while ") + what, !was ? "it did not rest before" : !up ? "it rested" : RST.now ? "" : "it did not rest afterwards");
    };
    never("the song plays, also where it is silent", [] { playAt(100, 0); }, [] { stopNow(false); });
    never("a key is held", [] { cmd("{\"cmd\":\"live\",\"n\":\"lead\",\"t\":\"on\",\"p\":57,\"v\":0.9}"); }, [] { cmd("{\"cmd\":\"live\",\"n\":\"lead\",\"t\":\"off\",\"p\":57}"); run(10.1, 128); });
    never("a track is armed", [] { cmd("{\"cmd\":\"played\",\"now\":\"[\\\"lead\\\"]\"}"); }, [] { cmd("{\"cmd\":\"played\",\"now\":\"[]\"}"); });
    never("a take is armed", [] { E.recArmed = true; }, [] { E.recArmed = false; });
    never("an input is open", [] { E.inOn = true; }, [] { E.inOn = false; });
    never("a track listens", [] { E.monWant = true; }, [] { E.monWant = false; });
    never("an export runs", [] { E.bouncing = true; }, [] { E.bouncing = false; });
    never("MIDI clock goes out", [] { thal::syncOut(true, true, false, 25); }, [] { thal::syncOut(false, true, false, 25); });
    never("the reference is heard", [] { thal::referenceLevel(true, 1); }, [] { thal::referenceLevel(false, 1); });
    if (const uint32_t lead = deviceByUid("al-null-1"); lead && deviceByUid("al-null-2"))   // the null devices; no output is open here, so the leader is named by hand
        never("another sound card plays along", [&] { cmd("{\"cmd\":\"cards\",\"list\":\"[{\\\"uid\\\":\\\"al-null-2\\\"}]\"}"); NPK.place(lead); }, [] { cmd("{\"cmd\":\"cards\",\"list\":\"[]\"}"); });
    never("a room is measured", [] { NPW.arm(SR, SR, 0, .1, al::room::Plan{}, false); }, [] { NPW.disarm(); });
    never("a plug-in's window shows", [] { gShown.did("open", "k", true, true, true); gShown.did("frame", "k", true, true, true); }, [] { gShown.did("app", "", false, true, false); });
    gShown.did("app", "", false, true, true); gShown.gone("k"); check(gShown.n == 0, "a window that is gone is forgotten");
    {   // a tail: the key's echoes and room ring out in full, then five seconds
        setup(true, 128, 6);
        cmd("{\"cmd\":\"live\",\"n\":\"lead\",\"t\":\"on\",\"p\":57,\"v\":0.9}"); run(0.2, 128); cmd("{\"cmd\":\"live\",\"n\":\"lead\",\"t\":\"off\",\"p\":57}");
        double loud = 0, slept = 0, t = 0; std::vector<float> x;
        while (t < 30 && slept == 0) { x.clear(); block(128, &x); t += 128.0 / SR; if (loudest(x) > 1e-7f) loud = t; if (RST.now) slept = t; }
        char s[80]; snprintf(s, sizeof s, "last sound %.2f s, asleep at %.2f s", loud, slept);
        check(loud > 0.5 && slept >= loud + 4.99 && slept >= 9.9 && slept < 30, "a tail rings out first", s);
    }

    // ---- what it saves here (a song without a plug-in: the engine renders no track while the song stands anyway)
    auto cost = [&](bool rest) { setup(rest, 128, 9); const auto t0 = std::chrono::steady_clock::now(); run(20, 128); return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 20 * 100; };
    const double c0 = cost(false), c1 = cost(true); printf("     the callback, song stopped: %.4f %% of a core awake, %.4f %% resting\n", c0, c1);
    checkPads(argc > 1 ? argv[1] : ".");
    printf("%d checks, %d failed\n", good + bad, bad); fflush(stdout);
    std::_Exit(bad ? 1 : 0);
}
