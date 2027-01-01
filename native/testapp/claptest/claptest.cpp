// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A small CLAP file for the checks (fortuan_native_play_test --plugins): "Fortuan Test Tone", an instrument whose level and
// steps are parameters, and "Fortuan Test Gain", an effect. It holds the host to the rules it can see: init and activate on
// the main thread, start_processing before process, a request_callback answered, a timer that comes. With FORTUAN_TEST_TIME set to
// a file it writes there what it is told about the song's place, a line for every new bar, signature or loop (nb_plugtime_check.py).
#include "../../third_party/clap/clap/clap.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
const char* const kSynth[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const char* const kFx[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_EQUALIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t kDesc[2] = {
    {CLAP_VERSION_INIT, "com.fortuan.test.tone", "Fortuan Test Tone", "Fortuan", "", "", "", "1.0", "", kSynth},
    {CLAP_VERSION_INIT, "com.fortuan.test.gain", "Fortuan Test Gain", "Fortuan", "", "", "", "1.0", "", kFx}};

struct P {
    clap_plugin_t plug{};
    const clap_host_t* host = nullptr;
    bool tone = false;
    std::atomic<double> level{-12}, steps{2};
    bool rescanned = false;
    char levelCookies[2]{};
    double sr = 48000, phase = 0; int key = -1; bool started = false;
    bool pedal = false, released = false;
    std::atomic<int> called{0}, ticks{0};
    std::string told;
    const clap_host_thread_pool_t* pool = nullptr; const clap_process_t* now = nullptr; float g = 1; std::atomic<int> pieces{0}, wrong{0}; int64_t yes = 0, no = 0;   // clap.thread-pool
};
P* me(const clap_plugin_t* p) { return (P*)p->plugin_data; }

void hear(P* p, const clap_event_transport_t* t) {
    const char* f = std::getenv("FORTUAN_TEST_TIME");
    if (!f || !t || !(t->flags & CLAP_TRANSPORT_IS_PLAYING)) return;
    auto beats = [](clap_beattime b) { return (double)b / (double)CLAP_BEATTIME_FACTOR; };
    const bool loop = t->flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE; char s[200];
    std::snprintf(s, sizeof s, "clap %d/%d bar %d at %.3f loop %.3f %.3f", t->tsig_num, t->tsig_denom, t->bar_number, beats(t->bar_start), loop ? beats(t->loop_start_beats) : 0, loop ? beats(t->loop_end_beats) : 0);
    if (p->told == s) return;
    p->told = s;
    if (FILE* o = std::fopen(f, "a")) { std::fprintf(o, "%s song %.3f\n", s, beats(t->song_pos_beats)); std::fclose(o); }
}

void event(P* p, const clap_event_header_t* h) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (h->type == CLAP_EVENT_PARAM_VALUE) {
        auto* v = (const clap_event_param_value_t*)h;
        if (v->param_id == 7 && v->cookie && v->cookie != &p->levelCookies[p->rescanned]) return;
        (v->param_id == 7 ? p->level : p->steps) = v->value;
    }
    if (const char* f = std::getenv("FORTUAN_TEST_FINGERS"))   // what the host says about notes, a line each (mpe_plug_check.py)
        if (FILE* o = std::fopen(f, "a")) {
            auto* n = (const clap_event_note_t*)h; auto* e = (const clap_event_note_expression_t*)h;
            if (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF) std::fprintf(o, "%s ch %d p %d id %d v %.2f\n", h->type == CLAP_EVENT_NOTE_ON ? "on" : "off", n->channel, n->key, (int)n->note_id, n->velocity);
            if (h->type == CLAP_EVENT_NOTE_EXPRESSION) std::fprintf(o, "expr type %d id %d v %.5f\n", (int)e->expression_id, (int)e->note_id, e->value);
            std::fclose(o);
        }
    if (h->type == CLAP_EVENT_NOTE_ON) { p->key = ((const clap_event_note_t*)h)->key; p->released = false; }
    if (h->type == CLAP_EVENT_NOTE_OFF && ((const clap_event_note_t*)h)->key == p->key) {
        p->released = true;
        if (!p->pedal) p->key = -1;
    }
    if (h->type == CLAP_EVENT_MIDI) {
        const auto* m = (const clap_event_midi_t*)h;
        if ((m->data[0] & 0xf0) == 0xb0 && m->data[1] == 64) {
            p->pedal = m->data[2] >= 64;
            if (!p->pedal && p->released) p->key = -1;
        }
    }
}

const clap_plugin_audio_ports_t ports = {
    [](const clap_plugin_t* p, bool in) -> uint32_t { return in && me(p)->tone ? 0 : 1; },
    [](const clap_plugin_t*, uint32_t, bool, clap_audio_port_info_t* i) { *i = {}; std::snprintf(i->name, sizeof i->name, "Main"); i->channel_count = 2; i->flags = CLAP_AUDIO_PORT_IS_MAIN; i->port_type = CLAP_PORT_STEREO; i->in_place_pair = CLAP_INVALID_ID; return true; }};
const clap_plugin_note_ports_t notes = {
    [](const clap_plugin_t* p, bool in) -> uint32_t { return in && me(p)->tone ? 1 : 0; },
    [](const clap_plugin_t*, uint32_t, bool, clap_note_port_info_t* i) {
        *i = {};
        i->supported_dialects = i->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
        if (std::getenv("FORTUAN_TEST_SUSTAIN")) i->supported_dialects |= CLAP_NOTE_DIALECT_MIDI;
        return true;
    }};
const clap_plugin_params_t params = {
    [](const clap_plugin_t*) -> uint32_t { return 2; },
    [](const clap_plugin_t* p, uint32_t k, clap_param_info_t* i) {
        P* x = me(p);
        *i = {}; i->id = k ? 9 : 7; i->flags = CLAP_PARAM_IS_AUTOMATABLE | (k ? CLAP_PARAM_IS_STEPPED : 0);
        if (!k) i->cookie = &x->levelCookies[x->rescanned];
        std::snprintf(i->name, sizeof i->name, k ? "Steps" : "Level");
        i->min_value = k ? 0 : (x->rescanned ? -120 : -60); i->max_value = k ? 4 : 0; i->default_value = k ? 2 : -12; return true; },
    [](const clap_plugin_t* p, clap_id id, double* v) { *v = id == 7 ? me(p)->level.load() : me(p)->steps.load(); return true; },
    [](const clap_plugin_t*, clap_id id, double v, char* b, uint32_t n) { std::snprintf(b, n, id == 7 ? "%.1f dB" : "%.0f", v); return true; },
    [](const clap_plugin_t*, clap_id, const char*, double*) { return false; },
    [](const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t*) {
        P* x = me(p);
        for (uint32_t i = 0; i < in->size(in); i++) event(x, in->get(in, i));
        if (!x->rescanned && std::getenv("FORTUAN_TEST_RESCAN")) {
            if (auto* h = (const clap_host_params_t*)x->host->get_extension(x->host, CLAP_EXT_PARAMS)) {
                x->rescanned = true;
                h->rescan(x->host, CLAP_PARAM_RESCAN_ALL);
            }
        }
    }};
const clap_plugin_state_t state = {   // written and read a few bytes at a time, as a host has to allow
    [](const clap_plugin_t* p, const clap_ostream_t* s) { double v[2] = {me(p)->level, me(p)->steps}; for (size_t i = 0; i < sizeof v; i += 4) if (s->write(s, (char*)v + i, 4) != 4) return false; return true; },
    [](const clap_plugin_t* p, const clap_istream_t* s) { double v[2]; size_t n = 0; while (n < sizeof v) { const int64_t k = s->read(s, (char*)v + n, sizeof v - n); if (k <= 0) return false; n += (size_t)k; } me(p)->level = v[0]; me(p)->steps = v[1]; return true; }};
const clap_plugin_timer_support_t timer = {[](const clap_plugin_t* p, clap_id) { me(p)->ticks++; }};

// the gain in 64 pieces, each on whatever thread the host likes; FORTUAN_TEST_POOL names a file for what came of it
const uint32_t kPieces = 64;
void piece(P* p, uint32_t k) {
    const auto* x = p->now; const uint32_t a = x->frames_count * k / kPieces, b = x->frames_count * (k + 1) / kPieces;
    for (uint32_t i = a; i < b; i++) for (int c = 0; c < 2; c++) x->audio_outputs[0].data32[c][i] = x->audio_inputs[0].data32[c][i] * p->g;
    p->pieces++;
}
const clap_plugin_thread_pool_t workers = {[](const clap_plugin_t* q, uint32_t k) {
    P* p = me(q);
    auto* t = (const clap_host_thread_check_t*)p->host->get_extension(p->host, CLAP_EXT_THREAD_CHECK);
    if ((t && !t->is_audio_thread(p->host)) || k >= kPieces || p->pool->request_exec(p->host, 1)) p->wrong++;   // asked from inside: the host has to say no
    piece(p, k); }};
bool shared(P* p, const clap_process_t* x, float g) {
    if (!p->pool) return false;
    p->now = x; p->g = g; p->pieces = 0;
    const bool ok = p->pool->request_exec(p->host, kPieces);
    if (ok && p->pieces != (int)kPieces) p->wrong++;
    (ok ? p->yes : p->no)++;
    if ((p->yes + p->no) % 50 == 1) if (FILE* o = std::fopen(std::getenv("FORTUAN_TEST_POOL"), "w")) { std::fprintf(o, "yes %lld no %lld wrong %d\n", (long long)p->yes, (long long)p->no, p->wrong.load()); std::fclose(o); }
    return ok;
}

const clap_plugin_t* make(const clap_host_t* host, bool tone) {
    P* p = new P; p->host = host; p->tone = tone;
    clap_plugin_t& c = p->plug;
    c.desc = &kDesc[tone ? 0 : 1]; c.plugin_data = p;
    c.init = [](const clap_plugin_t* p) {
        auto* t = (const clap_host_thread_check_t*)me(p)->host->get_extension(me(p)->host, CLAP_EXT_THREAD_CHECK);
        if (t && !t->is_main_thread(me(p)->host)) return false;
        if (std::getenv("FORTUAN_TEST_POOL")) me(p)->pool = (const clap_host_thread_pool_t*)me(p)->host->get_extension(me(p)->host, CLAP_EXT_THREAD_POOL);
        if (me(p)->pool && me(p)->pool->request_exec(me(p)->host, 4)) return false;   // outside of a block
        me(p)->host->request_callback(me(p)->host);
        if (auto* h = (const clap_host_timer_support_t*)me(p)->host->get_extension(me(p)->host, CLAP_EXT_TIMER_SUPPORT)) { clap_id id; h->register_timer(me(p)->host, 20, &id); }
        return true; };
    c.destroy = [](const clap_plugin_t* p) { delete me(p); };
    c.activate = [](const clap_plugin_t* p, double sr, uint32_t, uint32_t) { me(p)->sr = sr; return true; };
    c.deactivate = [](const clap_plugin_t*) {};
    c.start_processing = [](const clap_plugin_t* p) { return me(p)->started = true; };
    c.stop_processing = [](const clap_plugin_t* p) { me(p)->started = false; };
    c.reset = [](const clap_plugin_t*) {};
    c.process = [](const clap_plugin_t* q, const clap_process_t* x) -> clap_process_status {
        P* p = me(q);
        if (!p->started) return CLAP_PROCESS_ERROR;
        hear(p, x->transport);
        for (uint32_t i = 0; i < x->in_events->size(x->in_events); i++) event(p, x->in_events->get(x->in_events, i));
        const float g = (float)std::pow(10.0, p->level / 20);
        if (!p->tone && shared(p, x, g)) return CLAP_PROCESS_CONTINUE;
        for (uint32_t i = 0; i < x->frames_count; i++) {
            if (p->tone) {
                const float s = p->key < 0 ? 0.f : (float)std::sin(p->phase) * g;
                p->phase = std::fmod(p->phase + 6.283185307179586 * 440 * std::pow(2.0, (p->key - 69) / 12.0) / p->sr, 6.283185307179586);
                x->audio_outputs[0].data32[0][i] = x->audio_outputs[0].data32[1][i] = s;
            } else for (int c = 0; c < 2; c++) x->audio_outputs[0].data32[c][i] = x->audio_inputs[0].data32[c][i] * g;
        }
        return CLAP_PROCESS_CONTINUE; };
    c.get_extension = [](const clap_plugin_t* p, const char* id) -> const void* {
        if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &ports;
        if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS)) return me(p)->tone ? &notes : nullptr;
        if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &params;
        if (!std::strcmp(id, CLAP_EXT_STATE)) return &state;
        if (!std::strcmp(id, CLAP_EXT_TIMER_SUPPORT)) return &timer;
        if (!std::strcmp(id, CLAP_EXT_THREAD_POOL) && std::getenv("FORTUAN_TEST_POOL")) return &workers;
        return nullptr; };
    c.on_main_thread = [](const clap_plugin_t* p) { me(p)->called++; };
    return &c;
}
const clap_plugin_factory_t factory = {
    [](const clap_plugin_factory_t*) -> uint32_t { return 2; },
    [](const clap_plugin_factory_t*, uint32_t i) -> const clap_plugin_descriptor_t* { return i < 2 ? &kDesc[i] : nullptr; },
    [](const clap_plugin_factory_t*, const clap_host_t* h, const char* id) -> const clap_plugin_t* {
        for (int i = 0; i < 2; i++) if (!std::strcmp(id, kDesc[i].id)) return make(h, i == 0);
        return nullptr; }};
}  // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT, [](const char*) { return true; }, [] {},
    [](const char* id) -> const void* { return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &factory; }};
