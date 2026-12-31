// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Ableton Link without a network (engine/mix/np_link.h, thalamus/parts/link.inc): the engine is compiled into this program, its device
// callback is called by hand, and a made-up session with a clock of its own stands in for the others. What is measured is the sound:
// a song with a click on every beat, louder on the first of each bar, against the session's beat at the moment the click leaves.
//   allinkcheck [folder for its scene files]
#include <filesystem>
#include <random>
#include "../engine/thalamus/engine.cpp"

static int bad = 0, good = 0;
static std::string how;
#define check(ok, ...) do { const bool is = (ok); told(is, __VA_ARGS__); } while (0)   // first the question, then what it says
static void told(bool ok, const std::string& what, const std::string& more = "") {
    (ok ? good : bad)++; printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), more.empty() ? "" : "  ", more.c_str()); fflush(stdout);
}
static std::string num(double v) { char t[40]; snprintf(t, sizeof t, "%.3f", v); return t; }
static const int SR = 48000;
struct Fake : al::link::Session {
    double bpm = 120, beat0 = 0, us0 = 0, clock = 0; int n = 0, tempos = 0, gives = 0; bool play = false, share = false; double since = 0;
    std::mt19937 rnd{7}; double late = 0;
    int64_t now() override { return (int64_t)(clock + (late > 0 ? std::uniform_real_distribution<double>(0, late)(rnd) : 0)); }
    void take() override {} void give() override { gives++; }
    int peers() override { return n; } double tempo() override { return bpm; }
    double raw(double us) const { return beat0 + (us - us0) * bpm / 60e6; }
    double beatAt(double us, double) override { return raw(us); }
    void move(double b, double us) { beat0 = raw(us); us0 = us; bpm = b; }
    bool playing() override { return play; } double playingSince() override { return since; }
    void setTempo(double b, double us) override { move(b, us); tempos++; }
    void setBeat(double b, double us, double) override { if (n) { printf("FAIL the beat was moved under the others\n"); bad++; } beat0 = b; us0 = us; }
    void setPlaying(bool on, double us) override { play = on; since = us; }
    bool sharesPlay() override { return share; }
};
static Fake F; static double ppm = 0; static std::string dir;
struct Heard { std::vector<float> x; std::vector<double> at; };   // at: the session's clock when each block's first sample leaves
static const int B = 128;
static void run(double sec, Heard* h = nullptr) {
    static std::vector<float> L(8192), R(8192); float* o[2] = {L.data(), R.data()};
    for (long k = 0, to = std::lround(sec * SR / B); k < to; k++) {
        if (h) h->at.push_back(F.clock + E.outLat.load() / SR * 1e6);
        render(nullptr, o, 2, B); F.clock += B * 1e6 / SR * (1 + ppm * 1e-6);
        if (h) h->x.insert(h->x.end(), L.begin(), L.begin() + B);
    }
}
// every click: which song beat's level it has (1 = the first of a bar) and how many ms after a whole beat of the session it came
struct Click { bool one; double ms, phase; };
static std::vector<Click> clicks(const Heard& h) {
    std::vector<Click> r; float top = 0; for (size_t i = std::min(h.x.size(), (size_t)SR); i < h.x.size(); i++) top = std::max(top, std::fabs(h.x[i])); if (top < 1e-3f) return r;
    long quiet = SR, last = -SR; const float at = top * 0.02f;
    for (size_t i = 0; i < h.x.size(); i++) {
        if (std::fabs(h.x[i]) < at) { quiet++; continue; }
        if (quiet > SR / 25 && (long)i - last > SR / 4) { last = (long)i;
            float pk = 0; for (size_t j = i; j < std::min(h.x.size(), i + 2000); j++) pk = std::max(pk, std::fabs(h.x[j]));
            const double us = h.at[i / B] + (double)(i % B) * 1e6 / SR, b = F.raw(us);
            r.push_back({pk > top * 0.7f, (b - std::round(b)) * 60000 / F.bpm, al::link::wrap(b + 0.02, 4)});
        }
        quiet = 0;
    }
    return r;
}
static double delay0 = 0;   // from a click's place in the song to its first loud sample
static bool inStep(const std::vector<Click>& c, double ms, bool bars, std::string& how, size_t from = 0) {
    double worst = 0; bool ok = c.size() > from + 1;
    for (size_t i = from; i < c.size(); i++) { worst = std::max(worst, std::fabs(c[i].ms - delay0)); if (bars && i) ok = ok && c[i].one == (c[i].phase < 0.5); }
    how = "worst " + num(worst) + " ms, " + std::to_string(c.size()) + " clicks"; 
    if (getenv("LINK_SHOW") && !(ok && worst <= ms)) for (auto& k : c) printf("       %d %.3f ms, bar %.3f\n", k.one, k.ms, k.phase);
    return ok && worst <= ms;
}
static std::string scene(double bpm) {
    const std::string p = dir + "/link-" + std::to_string((int)(bpm * 10)) + ".json"; std::ofstream f(p);
    std::string a, b; for (int i = 0; i < 256; i++) (i % 4 ? b : a) += ((i % 4 ? b : a).empty() ? "" : ",") + std::string("{\"s\":") + std::to_string(i) + ",\"l\":0.1,\"p\":36,\"v\":1}";
    auto node = [&](const char* id, double vol, const std::string& n) { return std::string("{\"id\":\"") + id + "\",\"kind\":\"inst\",\"vol\":" + std::to_string(vol) + ",\"pan\":0,\"inst\":{\"preset\":\"kick\"},\"clips\":[{\"s\":0,\"l\":256,\"off\":0,\"notes\":[" + n + "]}]}"; };
    f << "{\"sr\":48000,\"quantum\":128,\"bpm\":" << bpm << ",\"master\":0.8,\"masterFx\":[],\"nodes\":[" << node("one", 0.8, a) << "," << node("rest", 0.4, b) << "],\"inputs\":{\"@master\":[{\"from\":\"one\"},{\"from\":\"rest\"}]}}";
    return p;
}
static void load(double bpm) { const std::string r = loadProject(scene(bpm)); if (r.compare(0, 9, "\"ok\":true") != 0) { printf("FAIL the scene loads: %s\n", r.c_str()); exit(1); } }
static void stopAll() { stopNow(false); run(0.3); loopSet(false, 0, 0); }
static void linkTo(bool on, int peers) { F.n = peers; LNK.on = on; }

int main(int argc, char** argv) {
    dir = argc > 1 ? argv[1] : "."; std::filesystem::create_directories(dir);
    thal::setSink([](const std::string&) {}, [] {}); E.rate = SR; E.outLat = 700; SincTable::get(); LNK.session = &F; F.clock = 5e6; F.late = 400;
    load(120); LNK.on = false;
    Heard off; playAt(0, 0); run(6, &off); stopAll();
    { for (size_t i = 0; i < off.x.size(); i++) if (std::fabs(off.x[i]) > 0.02f * *std::max_element(off.x.begin(), off.x.end())) { delay0 = i * 1000.0 / SR; break; } }
    printf("     a click is heard %.3f ms after its place\n", delay0);

    // ---- alone
    load(120); linkTo(true, 0); F.bpm = 90;
    Heard al; playAt(0, 0); run(6, &al);
    { size_t i = 0; while (i < al.x.size() && al.x[i] == off.x[i]) i++; check(al.x == off.x, "alone: the song sounds as without Link, bit for bit", "to sample " + std::to_string(i)); }
    check(std::fabs(F.bpm - 120) < 1e-6, "alone: the session takes the song's tempo");
    check(inStep(clicks(al), 0.8, true, how, 1), "alone: the session's beat stands where the song is", how);
    playAt(9.5, 0); run(0.5); { const double b = F.raw(F.clock + E.outLat / SR * 1e6); check(std::fabs(b - 10.5) < 0.01, "alone: a jump moves the session's beat along", num(b)); }
    stopAll();

    // ---- Play waits for the bar
    linkTo(true, 1);
    for (double phase : {0.0, 0.9, 1.7, 3.3, 3.99}) {
        F.beat0 = 100 * 4 + phase; F.us0 = F.clock; Heard h; playAt(0, 0); run(0.2); const double w = LNK.waitBeats; run(6, &h);
        check(inStep(clicks(h), 0.6, true, how), "Play at " + num(phase) + " of the bar starts on the next one", how + ", waited " + num(w)); stopAll();
    }
    { F.beat0 = 401.3; F.us0 = F.clock; Heard h; playAt(6, 0); run(5, &h); check(inStep(clicks(h), 0.6, true, how), "Play from the middle of a bar waits for the middle", how); stopAll(); }
    { F.beat0 = 401.3; F.us0 = F.clock; Heard h; playAt(0, 2000); run(9, &h); check(inStep(clicks(h), 0.6, true, how), "Play with a count-in ends on the bar", how); stopAll(); }

    // ---- while it plays
    for (double p : {150.0, -300.0}) {
        ppm = p; Heard h; playAt(0, 0); const uint64_t s0 = LNK.slips; run(100, &h); const auto c = clicks(h);
        check(inStep(c, 0.9, true, how), "a card " + num(p) + " millionths off stays in step for 100 s", how + ", " + std::to_string(LNK.slips - s0) + " samples"); 
        check(LNK.jumps == 0, "without a jump"); stopAll(); ppm = 0;
    }
    { Heard h; playAt(0, 0); run(3.1); playAt(33.25, 0); run(5, &h); check(inStep(clicks(h), 0.6, true, how, 1), "a jump while it plays goes on inside the bar", how); stopAll(); }
    { loopSet(true, 4, 12); playAt(4, 0); run(2); playAt(11.5, 0); Heard h; run(9, &h); check(inStep(clicks(h), 0.6, true, how, 1), "a jump near the loop's end stays in the loop", how);
      check(E.playFrame < 12.1 * 24000 && E.playFrame >= 4 * 24000, "and does not leave it"); stopAll(); }
    { loopSet(true, 0, 3); playAt(0, 0); Heard h; run(14, &h); check(inStep(clicks(h), 0.6, false, how), "a loop of three beats keeps the beat", how); check(LNK.jumps == 0, "without a jump"); stopAll(); }

    // ---- tempo
    { Heard h; playAt(0, 0); run(4); F.move(131, F.clock); LNK.followed(131); run(0.08); const int t0 = F.tempos; load(131); run(8); run(6, &h);
      check(F.tempos == t0 && std::fabs(F.bpm - 131) < 1e-6, "a tempo from the others is not sent back"); check(inStep(clicks(h), 0.9, true, how), "the song is in step at the new tempo", how); }
    { load(118); Heard h; run(1); check(std::fabs(F.bpm - 118) < 1e-6, "a tempo changed here goes to the others"); run(5); run(6, &h); check(inStep(clicks(h), 0.9, true, how), "and stays in step", how); stopAll(); }
    { LNK.fresh = true; load(120); run(0.2); check(std::fabs(F.bpm - 118) < 1e-6, "another song leaves the others' tempo alone"); LNK.followed(118); load(118); run(0.2); check(std::fabs(F.bpm - 118) < 1e-6, "and follows it"); }

    // ---- the others come
    { linkTo(true, 0); playAt(0, 0); run(3.3); const uint64_t j0 = LNK.jumps; F.n = 1; run(3); check(LNK.jumps == j0, "somebody joins: nothing moves here");
      F.beat0 += 1.37; run(0.6); Heard h; run(6, &h); check(LNK.jumps == j0 + 1, "joining the others: one jump"); check(inStep(clicks(h), 0.9, true, how), "then in step", how); stopAll(); }

    // ---- Play and Stop together
    { F.share = true; F.play = false; playAt(0, 0); run(6); check(F.play, "Play goes to the others"); const double b = E.playFrame / (48000 * 60 / 118.0), at = F.raw(F.clock + E.outLat / SR * 1e6) - b; check(at > F.raw(F.since) - 0.01 && at < F.raw(F.since) + 4, "before the song starts, so that all take the same bar", num(at - F.raw(F.since)));
      stopAll(); check(!F.play, "Stop goes to the others");
      F.beat0 = 799.97; F.us0 = F.clock; F.play = true; F.since = F.clock; run(0.06); LNK.joinStart = true; Heard h; playAt(0, 0); run(6, &h); const auto c = clicks(h);
      check(inStep(c, 0.6, true, how, 1), "Play from the others, a moment late: in step", how); check(E.playFrame > 5.6 * 24000 * 120 / 118, "and in the same bar", num(E.playFrame / 24000.0)); stopAll(); }
    LNK.on = false; { load(120); Heard h; playAt(0, 0); run(6, &h); check(h.x == off.x, "off again: the song sounds as before, bit for bit"); }
    printf("%d ok, %d failed\n", good, bad); return bad ? 1 : 0;
}
