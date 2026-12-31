// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A small LV2 bundle for the checks (fortuan_native_play_test --plugins): "Fortuan Test Tone LV2", an instrument whose level and
// steps are ports and whose tilt takes messages, and "Fortuan Test Gain LV2", an effect with one input and one output. The tone
// holds the host to what it can see: it is silent until the work it asked for in its first block has come back, and its tilt
// is kept in its settings, with a number for an address inside that the host has to translate.
#include "lv2/atom/atom.h"
#include "lv2/atom/util.h"
#include "lv2/buf-size/buf-size.h"
#include "lv2/core/lv2.h"
#include "lv2/midi/midi.h"
#include "lv2/options/options.h"
#include "lv2/patch/patch.h"
#include "lv2/state/state.h"
#include "lv2/time/time.h"
#include "lv2/urid/urid.h"
#include "lv2/worker/worker.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
#define TONE "https://fortuan.example/test/tone"
struct Tone {
    LV2_URID_Map* map = nullptr; LV2_Worker_Schedule* work = nullptr;
    LV2_URID midi = 0, object = 0, flt = 0, urid = 0, vec = 0, set = 0, prop = 0, value = 0, tilt = 0, place = 0, tempo = 0, unit = 0, perBar = 0, bar = 0;
    const LV2_Atom_Sequence* in = nullptr; LV2_Atom_Sequence* tell = nullptr; float* out[2] = {nullptr, nullptr}; const float* level = nullptr; const float* steps = nullptr; float* latency = nullptr;
    double sr = 48000, phase = 0; int key = -1, block = 0; bool asked = false, ready = false; std::atomic<float> t{0}; std::string told;
};
LV2_Handle make(const LV2_Descriptor*, double sr, const char*, const LV2_Feature* const* f) {
    Tone* p = new Tone; p->sr = sr; const LV2_Options_Option* o = nullptr; bool bounded = false;
    for (; *f; f++) {
        if (!std::strcmp((*f)->URI, LV2_URID__map)) p->map = (LV2_URID_Map*)(*f)->data;
        if (!std::strcmp((*f)->URI, LV2_WORKER__schedule)) p->work = (LV2_Worker_Schedule*)(*f)->data;
        if (!std::strcmp((*f)->URI, LV2_OPTIONS__options)) o = (const LV2_Options_Option*)(*f)->data;
        if (!std::strcmp((*f)->URI, LV2_BUF_SIZE__boundedBlockLength)) bounded = true;
    }
    if (!p->map || !p->work || !o || !bounded) { delete p; return nullptr; }
    const auto id = [&](const char* s) { return p->map->map(p->map->handle, s); };
    for (; o->key; o++) if (o->key == id(LV2_BUF_SIZE__maxBlockLength) && o->type == id(LV2_ATOM__Int)) p->block = *(const int32_t*)o->value;
    if (p->block < 1) { delete p; return nullptr; }
    p->midi = id(LV2_MIDI__MidiEvent); p->object = id(LV2_ATOM__Object); p->flt = id(LV2_ATOM__Float); p->urid = id(LV2_ATOM__URID); p->vec = id(LV2_ATOM__Vector); p->set = id(LV2_PATCH__Set);
    p->prop = id(LV2_PATCH__property); p->value = id(LV2_PATCH__value); p->tilt = id(TONE "#tilt"); p->place = id(LV2_TIME__Position); p->tempo = id(LV2_TIME__beatsPerMinute); p->unit = id(LV2_TIME__beatUnit); p->perBar = id(LV2_TIME__beatsPerBar); p->bar = id(LV2_TIME__bar);
    return p;
}
void hear(Tone* p, const LV2_Atom_Object* o) {   // with FORTUAN_TEST_TIME set to a file: a line for every place it is told
    const char* f = std::getenv("FORTUAN_TEST_TIME"); if (!f) return;
    const LV2_Atom *t = nullptr, *u = nullptr, *n = nullptr, *b = nullptr;
    lv2_atom_object_get(o, p->tempo, &t, p->unit, &u, p->perBar, &n, p->bar, &b, 0);
    if (!t || !u || !n || !b) return;
    char s[120]; std::snprintf(s, sizeof s, "lv2 %g/%d bar %lld tempo %g", ((const LV2_Atom_Float*)n)->body, ((const LV2_Atom_Int*)u)->body, (long long)((const LV2_Atom_Long*)b)->body, ((const LV2_Atom_Float*)t)->body);
    if (p->told == s) return;
    p->told = s;
    if (FILE* x = std::fopen(f, "a")) { std::fprintf(x, "%s\n", s); std::fclose(x); }
}
void run(LV2_Handle h, uint32_t n) {
    Tone* p = (Tone*)h;
    p->tell->atom.type = p->in->atom.type; p->tell->atom.size = sizeof(LV2_Atom_Sequence_Body); p->tell->body.unit = p->tell->body.pad = 0;
    *p->latency = 0;
    if ((int)n > p->block) std::abort();
    if (!p->asked) { p->asked = true; const int word = 421; p->work->schedule_work(p->work->handle, sizeof word, &word); }
    const float g = (float)std::pow(10.0, *p->level / 20) * (1 + 0.5f * p->t);
    uint32_t at = 0;
    const auto play = [&](uint32_t to) {
        for (; at < to; at++) {
            p->out[0][at] = p->out[1][at] = p->key < 0 || !p->ready ? 0.f : (float)std::sin(p->phase) * g;
            p->phase = std::fmod(p->phase + 6.283185307179586 * 440 * std::pow(2.0, (p->key - 69) / 12.0) / p->sr, 6.283185307179586);
        }
    };
    LV2_ATOM_SEQUENCE_FOREACH (p->in, e) {
        play((uint32_t)e->time.frames < n ? (uint32_t)e->time.frames : n);
        const uint8_t* m = (const uint8_t*)(e + 1);
        if (e->body.type == p->midi && e->body.size == 3) { if ((m[0] & 0xF0) == 0x90 && m[2]) p->key = m[1]; else if (((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90) && m[1] == p->key) p->key = -1; }
        else if (e->body.type == p->object) {
            const LV2_Atom_Object* o = (const LV2_Atom_Object*)&e->body; const LV2_Atom *a = nullptr, *v = nullptr;
            if (o->body.otype == p->place) hear(p, o);
            if (o->body.otype != p->set) continue;
            lv2_atom_object_get(o, p->prop, &a, p->value, &v, 0);
            if (a && v && a->type == p->urid && ((const LV2_Atom_URID*)a)->body == p->tilt && v->type == p->flt) p->t = ((const LV2_Atom_Float*)v)->body;
        }
    }
    play(n);
}
const LV2_Worker_Interface kWork = {
    [](LV2_Handle, LV2_Worker_Respond_Function f, LV2_Worker_Respond_Handle r, uint32_t n, const void* d) { return f(r, n, d); },
    [](LV2_Handle h, uint32_t n, const void* d) { int w = 0; if (n == sizeof w) std::memcpy(&w, d, n); if (w == 421) ((Tone*)h)->ready = true; return LV2_WORKER_SUCCESS; }, nullptr};
const LV2_State_Interface kState = {   // the tilt, beside a list of one address: that of the tilt
    [](LV2_Handle h, LV2_State_Store_Function f, LV2_State_Handle s, uint32_t, const LV2_Feature* const*) {
        Tone* p = (Tone*)h; const float t = p->t; const uint32_t list[3] = {4, p->urid, p->tilt};
        f(s, p->tilt, &t, sizeof t, p->flt, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
        return f(s, p->map->map(p->map->handle, TONE "#which"), list, sizeof list, p->vec, LV2_STATE_IS_POD); },
    [](LV2_Handle h, LV2_State_Retrieve_Function f, LV2_State_Handle s, uint32_t, const LV2_Feature* const*) {
        Tone* p = (Tone*)h; size_t n = 0; uint32_t type = 0, flags = 0;
        const uint32_t* w = (const uint32_t*)f(s, p->map->map(p->map->handle, TONE "#which"), &n, &type, &flags);
        if (!w || n != 12 || type != p->vec || w[1] != p->urid || w[2] != p->tilt) return LV2_STATE_ERR_UNKNOWN;
        if (const void* t = f(s, w[2], &n, &type, &flags)) if (type == p->flt && n == 4) p->t = *(const float*)t;
        return LV2_STATE_SUCCESS; }};

struct Gain { const float* in; float* out; const float* level; const float* mode; };
const LV2_Descriptor kAll[2] = {
    {TONE, make,
     [](LV2_Handle h, uint32_t i, void* d) {
         Tone* p = (Tone*)h;
         switch (i) { case 0: p->in = (const LV2_Atom_Sequence*)d; break; case 1: p->tell = (LV2_Atom_Sequence*)d; break; case 2: case 3: p->out[i - 2] = (float*)d; break;
                      case 4: p->level = (const float*)d; break; case 5: p->steps = (const float*)d; break; case 6: p->latency = (float*)d; break; default: break; } },
     nullptr, run, nullptr, [](LV2_Handle h) { delete (Tone*)h; },
     [](const char* u) -> const void* { return !std::strcmp(u, LV2_STATE__interface) ? (const void*)&kState : !std::strcmp(u, LV2_WORKER__interface) ? (const void*)&kWork : nullptr; }},
    {"https://fortuan.example/test/gain", [](const LV2_Descriptor*, double, const char*, const LV2_Feature* const*) -> LV2_Handle { return new Gain(); },
     [](LV2_Handle h, uint32_t i, void* d) { Gain* g = (Gain*)h; if (i == 0) g->in = (const float*)d; if (i == 1) g->out = (float*)d; if (i == 2) g->level = (const float*)d; if (i == 3) g->mode = (const float*)d; },
     nullptr,
     [](LV2_Handle h, uint32_t n) { Gain* g = (Gain*)h; const float k = (float)std::pow(10.0, *g->level / 20) * (*g->mode > 1 ? -1.f : 1.f); for (uint32_t i = 0; i < n; i++) g->out[i] = g->in[i] * k; },
     nullptr, [](LV2_Handle h) { delete (Gain*)h; }, nullptr}};
}  // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t i) { return i < 2 ? &kAll[i] : nullptr; }
