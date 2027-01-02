// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge end to end: the real engine plays through the bridge's card while this program is the other DAW, with the
// plug-in's own half (bridge/bridge_client.h) over the real shared memory. Checked: every frame comes back bit for bit, the
// delay is the one the plug-in reports, a click of the song lands on the DAW's beat to the sample, and sound sent in arrives.
//   aldawcheck [folder for its scene files]
#include <array>
#include <filesystem>
#include <random>
#include <clap/clap.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include "../bridge/bridge_client.h"
#include "../engine/thalamus/engine.cpp"

static int bad = 0, good = 0;
static void check(bool ok, const std::string& what, const std::string& more = "") {
    (ok ? good : bad)++; printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), more.empty() ? "" : "  ", more.c_str()); fflush(stdout);
}
static const int SR = 48000;
static std::string dir;
static std::string scene(double bpm) {
    const std::string p = dir + "/daw.json"; std::ofstream f(p);
    std::string a; for (int i = 0; i < 256; i++) a += (a.empty() ? "" : ",") + std::string("{\"s\":") + std::to_string(i) + ",\"l\":0.1,\"p\":36,\"v\":1}";
    f << "{\"sr\":48000,\"quantum\":128,\"bpm\":" << bpm << ",\"master\":0.8,\"masterFx\":[],\"nodes\":[{\"id\":\"one\",\"kind\":\"inst\",\"vol\":0.8,\"pan\":0,\"inst\":{\"preset\":\"kick\"},\"clips\":[{\"s\":0,\"l\":256,\"off\":0,\"notes\":[" << a << "]}]}],\"inputs\":{\"@master\":[{\"from\":\"one\"}]}}";
    return p;
}

// the built plug-in itself, as a DAW would load it
struct Clap {
    const clap_plugin_t* p = nullptr; clap_host_t host{};
    bool load(const char* file, uint32_t block) {
#ifdef _WIN32
        HMODULE h = LoadLibraryA(file); auto* e = h ? (const clap_plugin_entry_t*)GetProcAddress(h, "clap_entry") : nullptr;
#else
        void* h = dlopen(file, RTLD_NOW | RTLD_LOCAL); auto* e = h ? (const clap_plugin_entry_t*)dlsym(h, "clap_entry") : nullptr;
#endif
        if (!e || !e->init(file)) return false;
        auto* f = (const clap_plugin_factory_t*)e->get_factory(CLAP_PLUGIN_FACTORY_ID);
        host = {CLAP_VERSION, nullptr, "check", "Fortuan", "", "1", [](const clap_host_t*, const char*) -> const void* { return nullptr; }, [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};
        p = f ? f->create_plugin(f, &host, "com.fortuan.bridge.fx") : nullptr;
        if (!p || !p->init(p) || !p->activate(p, SR, 1, block)) return false;
        ((const clap_plugin_render_t*)p->get_extension(p, CLAP_EXT_RENDER))->set(p, CLAP_RENDER_OFFLINE);
        return p->start_processing(p);
    }
    uint32_t latency() { return ((const clap_plugin_latency_t*)p->get_extension(p, CLAP_EXT_LATENCY))->get(p); }
    double value(int id) { double v = -1; ((const clap_plugin_params_t*)p->get_extension(p, CLAP_EXT_PARAMS))->get_value(p, (clap_id)id, &v); return v; }
};
static std::vector<std::array<int, 4>> fromFortuan;   // frame, then the three bytes

struct Daw {
    al::daw::Client c; uint32_t block; bool playing = false; double bpm = 120, beat = 0; uint64_t pos = 0;
    std::vector<float> heard; std::vector<double> beats; std::mt19937 rnd{5}; bool vary = false, offline = true;
    float tone = 0;   // what the DAW's own track sends
    Clap* clap = nullptr; std::vector<std::array<uint8_t, 3>> say; uint32_t sayAt = 0;
    void run(double sec) {
        static float o[al::daw::OUT_CH][al::daw::MAX_BLOCK], in0[al::daw::MAX_BLOCK];
        float* out[al::daw::OUT_CH]; for (int k = 0; k < al::daw::OUT_CH; k++) out[k] = o[k];
        for (long left = std::lround(sec * SR); left > 0;) {
            const uint32_t n = (uint32_t)std::min<long>(left, vary ? 1 + rnd() % block : block);
            for (uint32_t i = 0; i < n; i++) in0[i] = tone * (float)std::sin((pos + i) * 0.01);
            const float* in[2] = {in0, in0};
            al::daw::Transport t; t.playing = playing; t.beat = beat; t.bpm = bpm;
            auto got = [&](uint32_t at, const uint8_t* b, int len) { fromFortuan.push_back({(int)(pos + at), b[0], len > 1 ? b[1] : 0, len > 2 ? b[2] : 0}); };
            if (!clap) { c.claim(); for (auto& m : say) c.midiIn(sayAt, m.data(), 3); say.clear(); c.process(in, out, n, t, offline, got); }
            else {
                clap_event_transport_t tr{}; tr.header = {sizeof tr, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
                tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
                tr.tempo = bpm; tr.song_pos_beats = (clap_beattime)std::llround(beat * CLAP_BEATTIME_FACTOR);
                struct Events { std::vector<clap_event_midi_t> v; } ev;
                for (auto& m : say) ev.v.push_back({{sizeof(clap_event_midi_t), sayAt, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0}, 0, {m[0], m[1], m[2]}});
                say.clear();
                clap_input_events_t ie{&ev, [](const clap_input_events_t* l) { return (uint32_t)((Events*)l->ctx)->v.size(); }, [](const clap_input_events_t* l, uint32_t i) { return (const clap_event_header_t*)&((Events*)l->ctx)->v[i].header; }};
                struct Sink { decltype(got)* f; } sink{&got};
                clap_output_events_t oe{&sink, [](const clap_output_events_t* l, const clap_event_header_t* h) { auto* m = (const clap_event_midi_t*)h; (*((Sink*)l->ctx)->f)(h->time, m->data, 3); return true; }};
                float* ic[2] = {in0, in0};
                clap_audio_buffer_t ab{ic, nullptr, 2, 0, 0}, ob[4];
                for (int b = 0; b < 4; b++) ob[b] = {out + 2 * b, nullptr, 2, 0, 0};
                clap_process_t pr{(int64_t)pos, n, &tr, &ab, ob, 1, 4, &ie, &oe};
                clap->p->process(clap->p, &pr);
            }
            // the DAW takes the reported delay back: what comes out now belongs that far earlier
            const uint32_t lat = clap ? clap->latency() : c.latency();
            for (uint32_t i = 0; i < n; i++) if (pos + i >= lat) { heard[(pos + i - lat)] = o[0][i]; }
            if (playing) beat += n * bpm / (60.0 * SR);
            pos += n; left -= (long)n;
            if (!offline) std::this_thread::sleep_for(std::chrono::microseconds(n * 1000000ull / SR));
        }
    }
};
// where each click of the song starts
static std::vector<size_t> clicks(const std::vector<float>& x, size_t from, size_t to) {
    std::vector<size_t> r; float top = 0; for (size_t i = from; i < to; i++) top = std::max(top, std::fabs(x[i]));
    size_t quiet = 4000;
    for (size_t i = from; i < to; i++) {
        if (std::fabs(x[i]) < top * 0.02f) { quiet++; continue; }
        if (quiet > 2000 && (r.empty() || i - r.back() > 8000)) r.push_back(i);
        quiet = 0;
    }
    return r;
}

int main(int argc, char** argv) {
    dir = argc > 1 ? argv[1] : "."; std::filesystem::create_directories(dir);
#ifndef _WIN32
    setenv("FORTUAN_DAW_NAME", ("aldawcheck" + std::to_string(al::daw::myPid())).c_str(), 1);
#else
    _putenv_s("FORTUAN_DAW_NAME", ("aldawcheck" + std::to_string(al::daw::myPid())).c_str());
#endif
    thal::setSink([](const std::string&) {}, [] {});
    for (uint32_t block : {64u, 512u, 2048u}) {
        printf("     ---- blocks of %u\n", block);
        Daw d; d.block = block; d.heard.assign(SR * 40, 0.f);
        d.c.activate(SR, block);
        d.run(0.1);   // the plug-in is there before Fortuan takes the card
        const std::string open = thal::openOutput(al::daw::UID, 0, 0, 0, "", 0);
        check(open.find("\"ok\":true") != std::string::npos, "Fortuan plays through the bridge", open.substr(0, 120));
        const std::string l = loadProject(scene(120)); check(l.compare(0, 9, "\"ok\":true") == 0, "the song loads", l.substr(0, 120));
        { std::lock_guard<std::mutex> g(E.cmdM); E.source = 4; }
        d.offline = false; d.run(0.4); d.offline = true;   // at a card's speed, so that Fortuan is heard from
        check(d.c.state == al::daw::Client::Connected, "the plug-in finds Fortuan");

        // the DAW starts at beat 0; the song's clicks are on every beat
        const size_t at = d.pos; d.playing = true; d.run(6);
        auto c = clicks(d.heard, at, at + SR * 5);
        check(c.size() >= 9, "the song plays in the DAW", std::to_string(c.size()) + " clicks");
        long worst = 0; size_t first = c.empty() ? 0 : c[0] - at;
        for (size_t i = 0; i < c.size(); i++) worst = std::max(worst, std::labs((long)(c[i] - at) - (long)(i * SR / 2 + first)));
        check(worst == 0, "every click the same distance from the DAW's beat", "worst " + std::to_string(worst) + " samples");
        check(first < 64, "and on it: the reported delay is the real one", "first click " + std::to_string(first) + " samples after the beat, delay reported " + std::to_string(d.c.latency()));

        // the DAW jumps, to a place that is no whole block
        d.playing = false; d.run(0.5); d.beat = 16.25; d.playing = true; const size_t at2 = d.pos; d.run(4);
        c = clicks(d.heard, at2 + 2000, at2 + SR * 3);
        const long want = (long)(0.75 * SR / 2) + (long)first;
        check(!c.empty() && std::labs((long)(c[0] - at2) - want) == 0, "started at beat 16.25: the next click on beat 17", c.empty() ? "no click" : std::to_string((long)(c[0] - at2) - want) + " samples off");
        d.beat = 40.5; const size_t at3 = d.pos; d.run(3);
        c = clicks(d.heard, at3 + 2000, at3 + SR * 2);
        check(!c.empty() && std::labs((long)(c[0] - at3) - (long)(0.5 * SR / 2 + first)) == 0, "a jump while it plays is followed", c.empty() ? "no click" : std::to_string((long)(c[0] - at3) - (long)(SR / 4 + first)) + " samples off");

        // blocks of any size, as some DAWs hand them over
        d.playing = false; d.run(0.5); d.beat = 0; d.vary = true; d.playing = true; const size_t at4 = d.pos; d.run(4); d.vary = false;
        c = clicks(d.heard, at4, at4 + SR * 3);
        worst = 0; for (size_t i = 0; i < c.size(); i++) worst = std::max(worst, std::labs((long)(c[i] - at4) - (long)(i * SR / 2 + first)));
        check(c.size() >= 5 && worst <= 2, "blocks of changing size stay in place", "worst " + std::to_string(worst) + " samples, " + std::to_string(c.size()) + " clicks");
        d.playing = false; d.run(0.5);
        check(!E.playing.load(), "the DAW stops, Fortuan stops");

        check(d.c.checked > SR && d.c.bad == 0, "bit for bit", std::to_string(d.c.checked) + " frames compared, " + std::to_string(d.c.bad) + " wrong");
        check(d.c.missed == 0, "no block missed", std::to_string(d.c.missed));
        // at the speed of a sound card, without waiting for Fortuan
        d.offline = false; const uint64_t m0 = d.c.missed; d.run(3);
        check(d.c.missed - m0 <= 2 && d.c.bad == 0, "in real time", std::to_string(d.c.missed - m0) + " blocks late");
        thal::closeOutput(); d.c.deactivate();
    }
    static std::vector<std::array<int, 3>> heard;
    al::daw::midiHook([](void*, const uint8_t* b, int n) { heard.push_back({b[0], n > 1 ? b[1] : 0, n > 2 ? b[2] : 0}); }, nullptr);
    for (const char* file : {(const char*)nullptr, argc > 2 ? argv[2] : (const char*)nullptr}) {
        static int round = 0; if (!file && round++) break;
        printf("     ---- notes%s\n", file ? ", and everything through the plug-in file" : "");
        Daw d; d.block = 256; d.heard.assign(SR * 20, 0.f); Clap cl; heard.clear(); fromFortuan.clear();
        if (file) { const bool ok = cl.load(file, d.block); check(ok, "the plug-in file loads"); if (!ok) break; d.clap = &cl; }
        else d.c.activate(SR, d.block);
        d.run(0.2);
        thal::openOutput(al::daw::UID, 0, 0, 0, "", 0); loadProject(scene(120)); { std::lock_guard<std::mutex> g(E.cmdM); E.source = 4; }
        d.offline = false; d.run(0.4); d.offline = true;
        const size_t at = d.pos; d.playing = true; d.run(3);
        auto c = clicks(d.heard, at, at + SR * 2);
        check(c.size() >= 3 && c[0] - at < 8, "the song plays on the DAW's beat", c.empty() ? "no click" : std::to_string(c[0] - at) + " samples");
        d.say = {{0x90, 60, 100}, {0x80, 60, 0}}; d.sayAt = 100; d.run(0.1);
        check(heard.size() == 2 && heard[0][0] == 0x90 && heard[0][1] == 60 && heard[0][2] == 100 && heard[1][0] == 0x80, "the DAW's notes reach Fortuan", std::to_string(heard.size()));
        const uint8_t note[3] = {0x90, 64, 90}; al::daw::sendMidi(note, 3); d.run(0.1);
        check(fromFortuan.size() == 1 && fromFortuan[0][1] == 0x90 && fromFortuan[0][2] == 64 && fromFortuan[0][3] == 90, "Fortuan's notes reach the DAW", std::to_string(fromFortuan.size()));
        d.playing = false; d.run(0.2);
        if (file) { check(cl.value(2) == 0 && cl.value(1) == 256 && cl.value(0) == 1, "it says: connected, 256 samples, bit-exact"); cl.p->stop_processing(cl.p); cl.p->deactivate(cl.p); cl.p->destroy(cl.p); }
        else { check(d.c.bad == 0 && d.c.checked > SR, "bit for bit"); d.c.deactivate(); }
        thal::closeOutput();
    }
    printf("%d ok, %d failed\n", good, bad); return bad ? 1 : 0;
}
