// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Catch playing another track's instrument (engine/core/note_send.h, bus_graph.h sentRun). A plucked tone on an audio track with
// Catch, and an instrument track with a test instrument ('crec', registered only here) that writes down what it gets. Checks: the
// note arrives, every note ends, the order of the tracks does not matter, the instrument track's own fader down changes nothing,
// Faintest holds quiet notes back, Catch with nowhere to go sends nothing, and switching Catch off lets the note go.
//   build/alcatchcheck
#include "../engine/mix/scene_load.h"
#include "../common/wav.h"
#include "../instruments/catch_tell.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

using namespace al;
static int fails = 0, oks = 0;
static void ok(bool c, const std::string& what) { if (c) { oks++; printf("ok   %s\n", what.c_str()); } else { fails++; printf("FAIL %s\n", what.c_str()); } }

struct Got { long f; int p; double v; bool on; };
static std::vector<Got> LOG; static long CLK = 0;
struct Rec : inst::Instrument {
    const std::vector<inst::ParamInfo>& params() const override { static std::vector<inst::ParamInfo> none; return none; }
    void onNoteOn(int p, double v) override { LOG.push_back({CLK, p, v, true}); }
    void onNoteOff(int p) override { LOG.push_back({CLK, p, 0, false}); }
    void onAllOff() override {}
    bool control(int, int, double) override { return true; }
    void renderSpan(float* L, float* R, int n) override { for (int i = 0; i < n; i++) L[i] = R[i] = 0; }
};
static std::string dir;
static const int SR = 48000, N = SR * 3;

// A4 then E4, struck and dying away, each 0.8 s
static void pluck(const std::string& name, float loud) {
    Wav w; w.sr = SR; w.ch = 2; w.data.assign((size_t)N * 2, 0.f);
    const double hz[2] = {440.0, 329.63}; const double at[2] = {0.2, 1.4};
    for (int k = 0; k < 2; k++) for (int i = 0; i < (int)(0.8 * SR); i++) {
        const double t = (double)i / SR; double x = 0;
        for (int h = 1; h <= 6; h++) x += std::sin(2 * M_PI * hz[k] * h * t) / h * std::exp(-t * h * 1.2);
        const float y = loud * (float)(x * std::min(1.0, t * 400) * std::min(1.0, (0.8 - t) * 40) * 0.5);
        const size_t j = (size_t)(at[k] * SR) + (size_t)i; w.data[j * 2] = w.data[j * 2 + 1] = y;
    }
    wavWrite(dir + "/" + name, w);
}
static std::unique_ptr<BusGraph> load(const std::string& catchP, bool instFirst = false, double instVol = 1, const std::string& wav = "a.wav") {
    const std::string a = "{\"id\":\"A\",\"in\":\"" + wav + "\",\"fx\":[{\"id\":\"c\",\"type\":\"catch\",\"on\":true,\"p\":{" + catchP + "}}]}";
    const std::string b = "{\"id\":\"B\",\"kind\":\"midi\",\"vol\":" + std::to_string(instVol) + ",\"inst\":{\"preset\":\"crec\"},\"clips\":[]}";
    const std::string f = dir + "/s.json";
    std::ofstream(f) << "{\"sr\":48000,\"bpm\":120,\"frames\":" << N << ",\"quantum\":128,\"nodes\":[" << (instFirst ? b + "," + a : a + "," + b)
                     << "],\"inputs\":{\"@master\":[{\"from\":\"A\"},{\"from\":\"B\"}]}}";
    std::unique_ptr<BusGraph> g(new BusGraph()); size_t fr = 0; std::string err;
    if (!loadScene(f, *g, fr, {}, err)) { printf("FAIL load: %s\n", err.c_str()); fails++; }
    return g;
}
static std::vector<Got> play(BusGraph& g, long to = N, long from = 0) {
    std::vector<float> l((size_t)g.quantum), r((size_t)g.quantum);
    for (long f = from; f < to; f += g.quantum) { CLK = f; g.renderQuantum((size_t)f, l.data(), r.data()); }
    return LOG;
}
static std::string line(const std::vector<Got>& v) { std::string s; for (size_t i = 0; i < v.size() && i < 24; i++) { char b[48]; snprintf(b, sizeof b, "%s%d@%.2f ", v[i].on ? "+" : "-", v[i].p, v[i].f / (double)SR); s += b; } return s; }
static bool balanced(const std::vector<Got>& v) { std::map<int, int> n; for (auto& x : v) { int& c = n[x.p]; if (x.on) { if (c) return false; c = 1; } else c = 0; } for (auto& x : n) if (x.second) return false; return true; }
static bool heard(const std::vector<Got>& v, int p, double from, double to) { for (auto& x : v) if (x.on && x.p == p && x.f >= from * SR && x.f < to * SR) return true; return false; }

int main() {
    registerCoreDevices();
    inst::instrumentRegistry()["crec"] = [] { return std::unique_ptr<inst::Instrument>(new Rec()); };
    dir = (std::filesystem::temp_directory_path() / "alcatch").string(); std::filesystem::create_directories(dir);
    pluck("a.wav", 0.8f); pluck("quiet.wav", 0.06f);
    const std::string to = "\"playT\":\"B\",\"release\":100";

    LOG.clear(); { auto g = load(to); play(*g); }
    ok(heard(LOG, 69, 0.2, 0.4) && heard(LOG, 64, 1.4, 1.6), "the instrument track gets A4 and E4: " + line(LOG));
    ok(!LOG.empty() && balanced(LOG), "every note ends");
    const auto first = LOG;
    LOG.clear(); { auto g = load(to, true); play(*g); }
    ok(line(LOG) == line(first), "the same with the instrument track listed first");
    LOG.clear(); { auto g = load(to, false, 0); play(*g); }
    ok(line(LOG) == line(first), "the same with the instrument track's fader down");
    LOG.clear(); { auto g = load("\"release\":100"); play(*g); }
    ok(LOG.empty(), "Catch with its own sound sends nothing");
    LOG.clear(); { auto g = load(to, false, 1, "quiet.wav"); play(*g); }
    ok(heard(LOG, 69, 0.2, 0.4), "a quiet pluck is heard without Faintest: " + line(LOG));
    LOG.clear(); { auto g = load(to + ",\"floor\":90", false, 1, "quiet.wav"); play(*g); }
    ok(LOG.empty(), "Faintest keeps it out: " + line(LOG));
    LOG.clear(); { auto g = load(to + ",\"floor\":40"); play(*g); }
    ok(heard(LOG, 69, 0.2, 0.4) && heard(LOG, 64, 1.4, 1.6) && balanced(LOG), "a loud pluck passes a line under it: " + line(LOG));
    LOG.clear(); { auto g = load(to); play(*g, SR / 2); g->nodes[0].chain->slot(0).on = false; play(*g, SR, SR / 2); }
    ok(!LOG.empty() && balanced(LOG), "Catch switched off lets its note go: " + line(LOG));

    // the track to play is gone: Catch sounds itself again; a bypassed one gets nothing and holds nothing
    {
        const auto loud = [&](const std::string& p) { LOG.clear(); auto g = load(p); std::vector<float> l((size_t)g->quantum), r((size_t)g->quantum); double e = 0;
            for (long f = 0; f < N; f += g->quantum) { CLK = f; g->renderQuantum((size_t)f, l.data(), r.data()); for (float x : g->nodes[0].oL) e += (double)x * x; } return e; };
        const double own = loud("\"release\":100"), played = loud(to), gone = loud("\"playT\":\"Z\",\"release\":100");
        ok(std::fabs(gone - own) < 0.01 * own && std::fabs(played - own) > 0.05 * own, "a missing track: Catch sounds itself (" + std::to_string(own) + " " + std::to_string(played) + " " + std::to_string(gone) + ")");
        LOG.clear(); auto g = load(to); play(*g, SR / 2); g->nodes[1].instByp = true; play(*g, SR * 7 / 10, SR / 2);
        const bool none = !g->nodes[1].sentN; g->nodes[1].instByp = false; play(*g, SR * 9 / 10, SR * 7 / 10);   // before the pluck itself ends
        ok(none && !LOG.empty() && balanced(LOG), "a bypassed instrument lets the note go: " + line(LOG));
    }

    // a full queue says so; taken out while its note sounds, Catch still tells the app the end
    {
        std::vector<catchn::Told> t; catchn::told(t); catchn::lost(); t.clear();
        for (int i = 0; i < 1100; i++) { catchn::Told e{}; e.pitch = (uint8_t)(i % 128); catchn::tell(e); }
        catchn::told(t); ok(t.size() == catchn::ToldQueue::kN && catchn::lost() && !catchn::lost(), "a full queue is noticed: " + std::to_string(t.size()));
        t.clear(); LOG.clear();
        { auto g = load(to + ",\"mo\":\"Port\""); g->ctx.taps = true; play(*g, SR / 2); catchn::told(t); }   // the graph goes with the note held
        catchn::told(t); int held = 0; for (auto& e : t) if (e.pitch == 69) held += e.kind == NoteSend::On ? 1 : e.kind == NoteSend::Off ? -1 : 0;
        ok(!t.empty() && held == 0, "a Catch taken away tells the end of its note");
    }

    // the playing project also tells the app (MIDI out, Record and Capture); an export tells nothing
    { std::vector<catchn::Told> t; catchn::told(t); LOG.clear(); auto g = load(to); play(*g); catchn::told(t);
      ok(t.empty(), "an export tells the app nothing");
      LOG.clear(); auto h = load(to + ",\"mo\":\"Port\""); h->ctx.taps = true; play(*h); catchn::told(t);
      ok(!t.empty() && std::string(t[0].to) == "B" && std::string(t[0].port) == "Port" && t[0].pitch == 69, "the playing project tells the app: the track, the port, the note"); }

    printf("%d ok, %d failed\n", oks, fails);
    return fails ? 1 : 0;
}
