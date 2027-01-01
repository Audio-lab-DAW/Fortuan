// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// al-apart-check <a VST3 with ARA: Celemony's ARATestPlugIn> ara: in the app and in a process of its own it plays the same, finds the
// same notes, keeps its edits; its process may end at any moment; and what all this costs.
struct AraTrack {
    std::shared_ptr<PluginInstance> p; std::shared_ptr<AraLink> l;
    bool open(const PluginInfo& info, bool apart, const std::string& name) {
        std::string err;
        plugUiSync([&] {
            auto m = apart ? apartCreate(info, "", err, true) : formatOf(info.path)->create(info, err);
            if (!m) return;
            p = std::shared_ptr<PluginInstance>(m.release(), plugUiDelete<PluginInstance>); l = AraLink::make(p, name, err);
            if (!l || !p->prepare(48000, 512, false, err)) { l.reset(); p.reset(); }
        });
        return need(p && l, name + (apart ? ": bound in its own process " : ": bound in the app ") + err);
    }
    std::string give(const std::vector<AraClip>& c) { std::string s; plugUiSync([&] { s = l->setClips(c, 48000, 120); }); return s; }
    std::string notes(const std::string& clip) {
        std::string s; for (int i = 0; i < 200; i++) { plugUiSync([&] { s = l->notesJson(clip); }); if (s.find("pending") == std::string::npos) break; plugUiSync([] { araPump(); }); rest(20); }
        return s;
    }
    // the song from `from` on, as VstFx plays it; false where a block was left out
    std::vector<float> play(long from, long frames, bool offline, double* each = nullptr) {
        std::vector<float> o; std::vector<float> a(kN), b(kN), z(kN, .125f); const float* in[2] = {z.data(), z.data()}; float* out[2] = {a.data(), b.data()};
        ProcessContext c; c.sampleRate = 48000; c.tempo = 120; c.playing = true; c.offline = offline; std::vector<double> t;
        for (long f = from; f < from + frames; f += kN) {
            c.samplePos = f; c.beat = f / 24000.0; const int64_t t0 = (int64_t)nowNs(); bool ok = false;
            if (l->enter()) { ok = p->process(in, 2, out, 2, kN, nullptr, 0, c); if (ok) l->levels(a.data(), b.data(), kN, f); l->leave(); }
            t.push_back(ms(t0)); if (!ok) { std::fill(a.begin(), a.end(), 9.f); std::fill(b.begin(), b.end(), 9.f); }
            o.insert(o.end(), a.begin(), a.end()); o.insert(o.end(), b.begin(), b.end());
        }
        if (each) { std::sort(t.begin(), t.end()); *each = t[t.size() / 2]; }
        return o;
    }
    void close() { plugUiSync([&] { l.reset(); p.reset(); }); }
};
void endOf(unsigned long pid) {
#ifdef _WIN32
    if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid)) { TerminateProcess(h, 3); CloseHandle(h); }
#else
    ::kill((pid_t)pid, SIGKILL);
#endif
}
std::shared_ptr<const std::vector<float>> noise(long n, uint32_t seed) {
    auto v = std::make_shared<std::vector<float>>((size_t)n); uint32_t x = seed; for (float& f : *v) { x = x * 1664525u + 1013904223u; f = ((int32_t)x) * (.5f / 2147483648.f); } return v;
}
void ara(const PluginInfo& info) {
    const auto L = noise(48000 * 6, 1), R = noise(48000 * 6, 2), M = noise(48000 * 4, 3);
    AraClip a; a.at = 1000; a.off = 500; a.len = 48000 * 3; a.L = L; a.R = R; a.src = "one.wav"; a.id = "c1"; a.gain = .5f; a.fi = 4000;
    AraClip b; b.at = 48000 * 4; b.off = 0; b.len = 48000 * 2; b.L = M; b.src = "two.wav"; b.id = "c2";
    auto same = [](const std::vector<float>& x, const std::vector<float>& y) { double d = 0; for (size_t i = 0; i < x.size() && i < y.size(); i++) d = std::max(d, (double)std::fabs(x[i] - y[i])); return x.size() == y.size() && d == 0; };
    auto pump = [] { std::vector<std::string> v; plugUiSync([&] { v = araPump(); }); return v; };
    std::vector<float> want; std::string notes; double inside = 0, outside = 0; char line[240];
    {
        AraTrack t; if (!t.open(info, false, "Voice")) return;
        t.give({a, b}); notes = t.notes("c1"); want = t.play(0, 48000 * 6, true, &inside);
        double loud = 0; for (float f : want) loud = std::max(loud, (double)std::fabs(f)); need(loud > .3 && loud < 1 && notes.find("[[") != std::string::npos, "it plays the clips and finds notes");
        t.close(); plugUiSync([] { araPump(); araSetArchives({}); });
    }
    AraTrack t, u; if (!t.open(info, true, "Voice")) return;
    const std::string said = t.give({a, b}); need(said.find("2 region(s) on 2 source(s)") != std::string::npos, "apart: " + said);
    need(t.notes("c1") == notes, "the same notes as in the app"); t.notes("c2"); pump(); rest(300); pump(); need(t.l->progress() == 2, "and it says that it is done");
    need(same(t.play(0, 48000 * 6, true, &outside), want), "the same sound, sample for sample");
    const int holds = t.l->holds(); AraClip a2 = a; a2.gain = .25f;
    need(t.give({a2, b}).empty() && t.l->holds() == holds, "a gain needs nothing of the plug-in"); const auto soft = t.play(20000, 12800, true); t.give({a, b});
    { const auto full = t.play(20000, 12800, true); double d = 0; for (size_t i = 0; i < full.size(); i++) d = std::max(d, (double)std::fabs(full[i] - 2 * soft[i])); need(d < 1e-6, "and is heard"); }
    AraClip away = a; away.at = 48000 * 7; need(t.give({a, b, away}).find("1 new") != std::string::npos && !same(t.play(48000 * 7, 12800, true), t.play(48000 * 11, 12800, true)), "a new clip on the same sound plays"); t.give({a, b});
    // a second track with it: the same document
    if (!u.open(info, true, "Second")) return;
    AraClip c = b; c.at = 0; c.id = "c3"; u.give({c}); need(apartPids().size() == 1, "two tracks, one process");
    std::string status; plugUiSync([&] { status = araStatusJson(); }); need(status.find("\"tracks\":2") != std::string::npos, "one document " + status.substr(0, 60)); u.notes("c3");
    std::vector<AraArchive> kept; plugUiSync([&] { kept = araStoreArchives(); }); need(kept.size() == 1 && !kept[0].data.empty(), "its edits are saved");
    for (int round = 0; round < 2; round++) {   // its process ends: at rest, and while it reads
        AraClip big = a; if (round) { big.L = noise(48000 * 200, 7); big.R = nullptr; big.src = "big.wav"; big.id = "c9"; big.at = 48000 * 20; }
        if (round) t.give({a, b, big});
        endOf(apartPids().at(0)); for (int i = 0; i < 400 && !(t.p->dead() && u.p->dead()); i++) rest(5);
        need(t.p->dead() && u.p->dead() && t.play(0, 1280, false)[0] == 9.f, round ? "its process ends while it reads a long sound" : "its process ends: both tracks go on without it");
        if (round) t.give({a, b});   // the song changes meanwhile
        const int64_t t0 = (int64_t)nowNs(); std::string err; bool back = false, two = false;
        back = t.p->revive({}, err); two = u.p->revive({}, err); std::snprintf(line, sizeof line, "both are back in %.0f ms ", ms(t0)); need(back && two && apartPids().size() == 1, line + err);
        need(same(t.play(0, 48000 * 6, true), want), "with the same clips and sound"); std::string n; plugUiSync([&] { n = t.l->notesJson("c1"); });
        need(n == notes, "and the saved edits, without a new analysis");
    }
    u.close(); t.close(); for (int i = 0; i < 200 && !apartPids().empty(); i++) rest(10);
    need(apartPids().empty() && !araAny(), "without a track with it, its process ends");
    plugUiSync([&] { kept = araStoreArchives(); }); need(kept.size() == 1, "its edits stay for an undo");
    if (!t.open(info, true, "Voice")) return;
    t.give({a, b}); { std::string n; plugUiSync([&] { n = t.l->notesJson("c1"); }); need(n == notes, "undo: they are back"); }
    // A restore can start while the old graph still owns its plug-in and that process is restarting.
    plugUiSync([] { araSetArchives({}); });
    endOf(apartPids().at(0));
    for (int i = 0; i < 400 && !t.p->dead(); i++) rest(5);
    std::string err;
    const bool restarted = t.p->dead() && t.p->revive({}, err);
    need(restarted, "the previous ARA process restarts before its graph is released " + err);
    if (restarted) need(t.notes("c1").find("[[") != std::string::npos, "the previous ARA process can still analyse its clip");
    t.close();
    plugUiSync([&] { kept = araStoreArchives(); });
    need(kept.empty(), "a restarted previous ARA process cannot repopulate the restored archive");
    pump();
    if (!t.open(info, true, "Long")) return;
    AraClip lo; lo.L = noise(48000L * 300, 9); lo.R = noise(48000L * 300, 10); lo.len = 48000L * 300; lo.src = "long.wav"; lo.id = "l"; double giveIn = 0, giveOut = 0; int64_t t0 = (int64_t)nowNs();
    t0 = (int64_t)nowNs(); t.give({lo}); giveOut = ms(t0); t.close();
    if (!t.open(info, false, "Long")) return;
    t0 = (int64_t)nowNs(); t.give({lo}); giveIn = ms(t0); t.close();
    std::snprintf(line, sizeof line, "a block of %d: %.1f us in the app, %.1f us apart (of %.0f). 5 minutes of stereo: %.0f ms to hand over and read in the app, %.0f apart", kN, inside * 1000, outside * 1000, kN / .048, giveIn, giveOut);
    plugUiSync([] { araShutdown(); });
    std::printf("     %s\n", line);
}
// one of this computer's own, apart, and again after its process ended: 2 = it plays the clip, 1 = as in the app (one that waits for
// a hand lets the track's sound through), 0 = neither. Nothing names it
int araReal(const PluginInfo& info) {
    auto wave = std::make_shared<std::vector<float>>(48000 * 4); for (size_t i = 0; i < wave->size(); i++) (*wave)[i] = .3f * (float)std::sin(i * .0288);
    AraClip c; c.L = wave; c.len = 48000 * 4; c.src = "tone.wav"; c.id = "c";
    auto loud = [](const std::vector<float>& v) { double e = 0; for (float f : v) if (f != 9.f) e += (double)f * f; return std::sqrt(e / std::max<size_t>(1, v.size())); };
    auto listen = [&](AraTrack& t) { double most = 0; for (int i = 0; i < 40 && most < .05; i++) { plugUiSync([] { araPump(); }); rest(100); most = std::max(most, loud(t.play(48000, 24000, true))); } return most; };
    const int was = bad; AraTrack in, out; double a = 0, b = 0, d = 0; bool back = false, left = false; std::string err;
    if (out.open(info, true, "ARA")) {
        out.give({c}); a = listen(out); std::vector<AraArchive> e; plugUiSync([&] { e = araStoreArchives(); }); left = !e.empty();
        for (unsigned long pid : apartPids()) endOf(pid);
        for (int i = 0; i < 400 && !out.p->dead(); i++) rest(5);
        back = out.p->revive({}, err); if (back) b = listen(out);
    }
    out.close();
    const int apartBad = bad - was; if (in.open(info, false, "ARA")) { in.give({c}); d = listen(in); } in.close(); plugUiSync([] { araPump(); araSetArchives({}); araShutdown(); });
    std::printf("     ara: apart %.3f, edits saved %d, back %d, %.3f; in the app %.3f\n", a, left, back, b, d);
    bad = was; const bool as = std::fabs(a - d) < .01 && std::fabs(b - d) < .01;
    return apartBad || !back || !as ? 0 : a > .15 ? 2 : 1;   // (the clip is .212, the track's sound .125)
}
