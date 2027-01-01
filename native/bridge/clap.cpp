// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge as a CLAP plug-in (bridge_client.h does the work). Two entries: an instrument (the DAW's notes play in
// Fortuan) and an effect (a track of the DAW goes into Fortuan). Stereo in; out: Fortuan's mix and three more pairs.
// Headers: third_party/clap (MIT). No window of its own: the DAW shows the four read-only values.
#include "bridge_client.h"
#include <clap/clap.h>
#include <cstdio>

namespace {
using al::daw::Client;
constexpr int PAIRS = al::daw::OUT_CH / 2;
enum { STATUS, DELAY, WRONG, LATE, PARAMS };

struct Plug {
    clap_plugin_t clap{};
    const clap_host_t* host = nullptr;
    Client c;
    bool offline = false;
    uint32_t told = 0;
    double value[PARAMS] = {};
    float scratch[2][al::daw::MAX_BLOCK];
};
Plug& of(const clap_plugin_t* p) { return *(Plug*)p->plugin_data; }

// audio ports
uint32_t audioCount(const clap_plugin_t*, bool in) { return in ? 1 : PAIRS; }
bool audioGet(const clap_plugin_t*, uint32_t i, bool in, clap_audio_port_info_t* d) {
    if (i >= (in ? 1u : (uint32_t)PAIRS)) return false;
    *d = {}; d->id = in ? 100 : i; d->channel_count = 2; d->port_type = CLAP_PORT_STEREO; d->in_place_pair = CLAP_INVALID_ID;
    d->flags = i == 0 ? CLAP_AUDIO_PORT_IS_MAIN : 0;
    if (in) std::snprintf(d->name, sizeof d->name, "To Fortuan");
    else if (i == 0) std::snprintf(d->name, sizeof d->name, "Fortuan mix");
    else std::snprintf(d->name, sizeof d->name, "Fortuan %u-%u", 2 * i + 1, 2 * i + 2);
    return true;
}
const clap_plugin_audio_ports_t audioPorts{audioCount, audioGet};
uint32_t noteCount(const clap_plugin_t*, bool) { return 1; }
bool noteGet(const clap_plugin_t*, uint32_t i, bool in, clap_note_port_info_t* d) {
    if (i) return false;
    *d = {}; d->id = in ? 200 : 201; d->supported_dialects = d->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
    std::snprintf(d->name, sizeof d->name, in ? "MIDI to Fortuan" : "MIDI from Fortuan");
    return true;
}
const clap_plugin_note_ports_t notePorts{noteCount, noteGet};

// parameters: what the bridge says about itself
uint32_t paramCount(const clap_plugin_t*) { return PARAMS; }
bool paramInfo(const clap_plugin_t*, uint32_t i, clap_param_info_t* d) {
    static const char* names[] = {"Fortuan", "Delay (samples, corrected)", "Frames not bit-exact", "Blocks too late"};
    if (i >= PARAMS) return false;
    *d = {}; d->id = i; d->flags = CLAP_PARAM_IS_READONLY | CLAP_PARAM_IS_STEPPED; d->max_value = i == STATUS ? 2 : 1e9;
    std::snprintf(d->name, sizeof d->name, "%s", names[i]);
    return true;
}
bool paramValue(const clap_plugin_t* p, clap_id id, double* v) { if (id >= PARAMS) return false; *v = of(p).value[id]; return true; }
bool paramText(const clap_plugin_t*, clap_id id, double v, char* out, uint32_t n) {
    if (id >= PARAMS) return false;
    if (id == STATUS) std::snprintf(out, n, "%s", v == 1 ? "Connected" : v == 2 ? "Another Bridge is in use" : "Not running");
    else if (id == WRONG && v == 0) std::snprintf(out, n, "None: bit-exact");
    else std::snprintf(out, n, "%.0f", v);
    return true;
}
bool paramFromText(const clap_plugin_t*, clap_id, const char*, double*) { return false; }
void flush(const clap_plugin_t*, const clap_input_events_t*, const clap_output_events_t*) {}
const clap_plugin_params_t params{paramCount, paramInfo, paramValue, paramText, paramFromText, flush};

uint32_t latencyGet(const clap_plugin_t* p) { return of(p).told = of(p).c.latency(); }
const clap_plugin_latency_t latency{latencyGet};
bool realtimeNeeded(const clap_plugin_t*) { return false; }
bool renderSet(const clap_plugin_t* p, clap_plugin_render_mode m) { of(p).offline = m == CLAP_RENDER_OFFLINE; return true; }
const clap_plugin_render_t render{realtimeNeeded, renderSet};

bool init(const clap_plugin_t*) { return true; }
void destroy(const clap_plugin_t* p) { delete &of(p); }
bool activate(const clap_plugin_t* p, double rate, uint32_t, uint32_t most) { return most <= al::daw::MAX_BLOCK && of(p).c.activate(rate, most); }
void deactivate(const clap_plugin_t* p) { of(p).c.deactivate(); }
bool start(const clap_plugin_t*) { return true; }
void stop(const clap_plugin_t*) {}
void reset(const clap_plugin_t*) {}

clap_process_status process(const clap_plugin_t* p, const clap_process_t* pr) {
    Plug& P = of(p);
    const uint32_t n = pr->frames_count;
    if (!n || n > al::daw::MAX_BLOCK) return CLAP_PROCESS_CONTINUE;
    al::daw::Transport t;
    if (const clap_event_transport_t* tr = pr->transport) {
        t.playing = (tr->flags & CLAP_TRANSPORT_IS_PLAYING) && (tr->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE);
        if (tr->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) t.beat = (double)tr->song_pos_beats / CLAP_BEATTIME_FACTOR;
        if (tr->flags & CLAP_TRANSPORT_HAS_TEMPO) t.bpm = tr->tempo;
    }
    P.c.claim();
    for (uint32_t i = 0, k = pr->in_events->size(pr->in_events); i < k; i++) {
        const clap_event_header_t* h = pr->in_events->get(pr->in_events, i);
        if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_MIDI) continue;
        const auto* m = (const clap_event_midi_t*)h;
        const int status = m->data[0] & 0xF0;
        P.c.midiIn(std::min(h->time, n - 1), m->data, status == 0xC0 || status == 0xD0 ? 2 : 3);
    }
    const float* in[2] = {nullptr, nullptr};
    if (pr->audio_inputs_count && pr->audio_inputs[0].data32 && pr->audio_inputs[0].channel_count) {
        in[0] = pr->audio_inputs[0].data32[0];
        in[1] = pr->audio_inputs[0].data32[pr->audio_inputs[0].channel_count > 1 ? 1 : 0];
    }
    float* out[al::daw::OUT_CH] = {};
    for (uint32_t b = 0; b < pr->audio_outputs_count && b < (uint32_t)PAIRS; b++)
        for (uint32_t c = 0; c < 2 && c < pr->audio_outputs[b].channel_count; c++)
            if (pr->audio_outputs[b].data32) out[2 * b + c] = pr->audio_outputs[b].data32[c];
    // a DAW may hand in and out the same memory: the input is taken before anything is written
    for (int c = 0; c < 2; c++) if (in[c]) { std::memcpy(P.scratch[c], in[c], sizeof(float) * n); in[c] = P.scratch[c]; }
    P.c.process(in, out, n, t, P.offline, [&](uint32_t at, const uint8_t* b, int len) {
        clap_event_midi_t m{};
        m.header = {sizeof m, at, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
        for (int i = 0; i < len && i < 3; i++) m.data[i] = b[i];
        if (pr->out_events) pr->out_events->try_push(pr->out_events, &m.header);
    });
    P.value[STATUS] = P.c.state; P.value[DELAY] = P.c.latency(); P.value[WRONG] = (double)P.c.bad; P.value[LATE] = (double)P.c.missed;
    if (P.told && P.told != P.c.latency()) { P.told = 0; P.host->request_callback(P.host); }
    return CLAP_PROCESS_CONTINUE;
}
const void* extension(const clap_plugin_t*, const char* id) {
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
    if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS)) return &notePorts;
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &params;
    if (!std::strcmp(id, CLAP_EXT_LATENCY)) return &latency;
    if (!std::strcmp(id, CLAP_EXT_RENDER)) return &render;
    return nullptr;
}
void onMain(const clap_plugin_t* p) { of(p).host->request_restart(of(p).host); }   // the delay changed: the DAW asks again

const char* const instrumentFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_UTILITY, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const char* const effectFeatures[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t descriptors[] = {
    {CLAP_VERSION, "com.fortuan.bridge", "Fortuan Bridge", "Fortuan", "", "", "", "1.0.0", "Plays Fortuan inside this DAW", instrumentFeatures},
    {CLAP_VERSION, "com.fortuan.bridge.fx", "Fortuan Bridge FX", "Fortuan", "", "", "", "1.0.0", "Sends a track into Fortuan and back", effectFeatures},
};
uint32_t count(const clap_plugin_factory_t*) { return 2; }
const clap_plugin_descriptor_t* descriptor(const clap_plugin_factory_t*, uint32_t i) { return i < 2 ? &descriptors[i] : nullptr; }
const clap_plugin_t* create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    for (const auto& d : descriptors)
        if (!std::strcmp(id, d.id)) {
            auto* P = new Plug;
            P->host = host;
            P->clap = {&d, P, init, destroy, activate, deactivate, start, stop, reset, process, extension, onMain};
            return &P->clap;
        }
    return nullptr;
}
const clap_plugin_factory_t factory{count, descriptor, create};
bool entryInit(const char*) { return true; }
void entryDeinit() {}
const void* entryFactory(const char* id) { return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &factory; }
}  // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{CLAP_VERSION, entryInit, entryDeinit, entryFactory};
