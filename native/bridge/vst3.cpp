// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge as a VST3 plug-in (bridge_client.h does the work), the same as clap.cpp: an instrument and an effect,
// stereo in, Fortuan's mix and three more pairs out, notes both ways. VST 3 SDK (MIT).
#include "bridge_client.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/base/ustring.h"
#include <cmath>
#include <cstdio>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {
constexpr int PAIRS = al::daw::OUT_CH / 2;
enum : ParamID { STATUS = 0, DELAY, WRONG, LATE, PARAMS, CC0 = 1000 };   // CC0 + channel*200 + controller
constexpr double MOST = 1000000;

// a number shown as it is
struct Said : Parameter {
    Said(const char* title, ParamID id) {
        UString(info.title, 128).fromAscii(title);
        info.id = id; info.stepCount = 0; info.flags = ParameterInfo::kIsReadOnly;
    }
    void toString(ParamValue v, String128 s) const SMTG_OVERRIDE {
        char t[64];
        const long long n = std::llround(v * MOST);
        if (info.id == STATUS) std::snprintf(t, sizeof t, "%s", n == 1 ? "Connected" : n == 2 ? "Another Bridge is in use" : "Not running");
        else if (info.id == WRONG && n == 0) std::snprintf(t, sizeof t, "None: bit-exact");
        else std::snprintf(t, sizeof t, "%lld", n);
        UString(s, 128).fromAscii(t);
    }
};

class Bridge : public SingleComponentEffect, public IMidiMapping {
public:
    explicit Bridge(bool fx) : effect(fx) {}
    static FUnknown* instrument(void*) { return (IAudioProcessor*)new Bridge(false); }
    static FUnknown* audioEffect(void*) { return (IAudioProcessor*)new Bridge(true); }

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE {
        const tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        addAudioInput(STR16("To Fortuan"), SpeakerArr::kStereo, kMain, effect ? BusInfo::kDefaultActive : 0);
        addAudioOutput(STR16("Fortuan mix"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Fortuan 3-4"), SpeakerArr::kStereo, kAux, 0);
        addAudioOutput(STR16("Fortuan 5-6"), SpeakerArr::kStereo, kAux, 0);
        addAudioOutput(STR16("Fortuan 7-8"), SpeakerArr::kStereo, kAux, 0);
        addEventInput(STR16("MIDI to Fortuan"), 16);
        addEventOutput(STR16("MIDI from Fortuan"), 16);
        parameters.addParameter(new Said("Fortuan", STATUS));
        parameters.addParameter(new Said("Delay (samples, corrected)", DELAY));
        parameters.addParameter(new Said("Frames not bit-exact", WRONG));
        parameters.addParameter(new Said("Blocks too late", LATE));
        for (int ch = 0; ch < 16; ch++)
            for (int cc = 0; cc < 130; cc++) {
                char t[32]; std::snprintf(t, sizeof t, "MIDI %d controller %d", ch + 1, cc);
                String128 s; UString(s, 128).fromAscii(t);
                parameters.addParameter(s, nullptr, 0, cc == kPitchBend ? 0.5 : 0, ParameterInfo::kIsHidden, CC0 + ch * 200 + cc);
            }
        return kResultOk;
    }
    tresult PLUGIN_API getMidiControllerAssignment(int32 bus, int16 channel, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE {
        if (bus != 0 || channel < 0 || channel > 15 || cc < 0 || cc >= 130) return kResultFalse;
        id = CC0 + channel * 200 + cc;
        return kResultTrue;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 ni, SpeakerArrangement* out, int32 no) SMTG_OVERRIDE {
        for (int32 i = 0; i < ni; i++) if (in[i] != SpeakerArr::kStereo) return kResultFalse;
        for (int32 i = 0; i < no; i++) if (out[i] != SpeakerArr::kStereo) return kResultFalse;
        return SingleComponentEffect::setBusArrangements(in, ni, out, no);
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) SMTG_OVERRIDE { return size == kSample32 ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API setActive(TBool on) SMTG_OVERRIDE {
        if (on) { if (processSetup.maxSamplesPerBlock > (int32)al::daw::MAX_BLOCK || !c.activate(processSetup.sampleRate, (uint32_t)processSetup.maxSamplesPerBlock)) return kResultFalse; }
        else c.deactivate();
        return SingleComponentEffect::setActive(on);
    }
    uint32 PLUGIN_API getLatencySamples() SMTG_OVERRIDE { return told = c.latency(); }
    uint32 PLUGIN_API getTailSamples() SMTG_OVERRIDE { return kInfiniteTail; }   // it sounds without any input: never put to sleep
    // the DAW hands the values back on its main thread: a delay that changed is said there
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) SMTG_OVERRIDE {
        const tresult r = SingleComponentEffect::setParamNormalized(id, v);
        const uint32 now = (uint32)std::llround(v * MOST);
        if (id == DELAY && told && now && now != told && componentHandler) { told = 0; componentHandler->restartComponent(kLatencyChanged); }
        return r;
    }

    tresult PLUGIN_API process(ProcessData& d) SMTG_OVERRIDE {
        const uint32 n = (uint32)d.numSamples;
        if (!n || n > al::daw::MAX_BLOCK) return kResultOk;
        al::daw::Transport t;
        if (const ProcessContext* x = d.processContext) {
            const bool placed = x->state & ProcessContext::kProjectTimeMusicValid;
            t.playing = (x->state & ProcessContext::kPlaying) && placed;
            if (placed) t.beat = x->projectTimeMusic;
            if (x->state & ProcessContext::kTempoValid) t.bpm = x->tempo;
        }
        c.claim();
        midiToFortuan(d, n);
        const float* in[2] = {nullptr, nullptr};
        if (d.numInputs && d.inputs[0].numChannels && d.inputs[0].channelBuffers32) {
            for (int k = 0; k < 2; k++)
                if (const float* p = d.inputs[0].channelBuffers32[d.inputs[0].numChannels > k ? k : 0]) {
                    std::memcpy(scratch[k], p, sizeof(float) * n);   // in and out may be the same memory
                    in[k] = scratch[k];
                }
        }
        float* out[al::daw::OUT_CH] = {};
        for (int32 b = 0; b < d.numOutputs && b < PAIRS; b++) {
            for (int32 k = 0; k < 2 && k < d.outputs[b].numChannels; k++)
                if (d.outputs[b].channelBuffers32) out[2 * b + k] = d.outputs[b].channelBuffers32[k];
            d.outputs[b].silenceFlags = 0;
        }
        c.process(in, out, n, t, processSetup.processMode == kOffline, [&](uint32_t at, const uint8_t* b, int len) { midiFromFortuan(d, at, b, len); });
        say(d, STATUS, c.state); say(d, DELAY, c.latency()); say(d, WRONG, (double)c.bad); say(d, LATE, (double)c.missed);
        return kResultOk;
    }

    OBJ_METHODS(Bridge, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE(IMidiMapping)
    END_DEFINE_INTERFACES(SingleComponentEffect)
    REFCOUNT_METHODS(SingleComponentEffect)

private:
    static uint8_t seven(double v) { return (uint8_t)std::max(0L, std::min(127L, std::lround(v * 127))); }
    void midiToFortuan(ProcessData& d, uint32 n) {
        // notes and controllers come in two lists; Fortuan takes them in the order of their frames
        struct M { uint32 at; uint8_t b[3]; int len; };
        M list[512]; int k = 0;
        auto add = [&](int32 at, int status, int a, int b, int len) {
            if (k < 512) list[k++] = {(uint32)std::max(0, std::min<int32>(at, (int32)n - 1)), {(uint8_t)status, (uint8_t)a, (uint8_t)b}, len};
        };
        if (IEventList* ev = d.inputEvents)
            for (int32 i = 0; i < ev->getEventCount(); i++) {
                Event e{};
                if (ev->getEvent(i, e) != kResultOk) continue;
                if (e.type == Event::kNoteOnEvent) add(e.sampleOffset, 0x90 | (e.noteOn.channel & 15), e.noteOn.pitch & 127, std::max<int>(1, seven(e.noteOn.velocity)), 3);
                else if (e.type == Event::kNoteOffEvent) add(e.sampleOffset, 0x80 | (e.noteOff.channel & 15), e.noteOff.pitch & 127, seven(e.noteOff.velocity), 3);
                else if (e.type == Event::kPolyPressureEvent) add(e.sampleOffset, 0xA0 | (e.polyPressure.channel & 15), e.polyPressure.pitch & 127, seven(e.polyPressure.pressure), 3);
            }
        if (IParameterChanges* ch = d.inputParameterChanges)
            for (int32 i = 0; i < ch->getParameterCount(); i++) {
                IParamValueQueue* q = ch->getParameterData(i);
                if (!q || q->getParameterId() < CC0) continue;
                const int rel = (int)(q->getParameterId() - CC0), channel = rel / 200, cc = rel % 200;
                for (int32 p = 0; p < q->getPointCount(); p++) {
                    int32 at; ParamValue v;
                    if (q->getPoint(p, at, v) != kResultOk) continue;
                    if (cc == kPitchBend) { const int x = (int)std::lround(v * 16383); add(at, 0xE0 | channel, x & 127, x >> 7, 3); }
                    else if (cc == kAfterTouch) add(at, 0xD0 | channel, seven(v), 0, 2);
                    else if (cc < 128) add(at, 0xB0 | channel, cc, seven(v), 3);
                }
            }
        std::stable_sort(list, list + k, [](const M& a, const M& b) { return a.at < b.at; });
        for (int i = 0; i < k; i++) c.midiIn(list[i].at, list[i].b, list[i].len);
    }
    static void midiFromFortuan(ProcessData& d, uint32 at, const uint8_t* b, int len) {
        if (!d.outputEvents || len < 1) return;
        Event e{}; e.sampleOffset = (int32)at;
        const int status = b[0] & 0xF0, channel = b[0] & 15, a = len > 1 ? b[1] : 0, x = len > 2 ? b[2] : 0;
        if (status == 0x90 && x) { e.type = Event::kNoteOnEvent; e.noteOn = {(int16)channel, (int16)a, 0.f, x / 127.f, 0, -1}; }
        else if (status == 0x80 || status == 0x90) { e.type = Event::kNoteOffEvent; e.noteOff = {(int16)channel, (int16)a, x / 127.f, -1, 0.f}; }
        else if (status == 0xA0) { e.type = Event::kPolyPressureEvent; e.polyPressure = {(int16)channel, (int16)a, x / 127.f, -1}; }
        else {
            e.type = Event::kLegacyMIDICCOutEvent;
            e.midiCCOut.channel = (int8)channel;
            if (status == 0xB0) { e.midiCCOut.controlNumber = (uint8)a; e.midiCCOut.value = (int8)x; }
            else if (status == 0xD0) { e.midiCCOut.controlNumber = kAfterTouch; e.midiCCOut.value = (int8)a; }
            else if (status == 0xE0) { e.midiCCOut.controlNumber = kPitchBend; e.midiCCOut.value = (int8)a; e.midiCCOut.value2 = (int8)x; }
            else if (status == 0xC0) { e.midiCCOut.controlNumber = kCtrlProgramChange; e.midiCCOut.value = (int8)a; }
            else return;
        }
        d.outputEvents->addEvent(e);
    }
    void say(ProcessData& d, ParamID id, double v) {
        if (saidValue[id] == v || !d.outputParameterChanges) return;
        saidValue[id] = v;
        int32 i = 0;
        if (IParamValueQueue* q = d.outputParameterChanges->addParameterData(id, i)) q->addPoint(0, v / MOST, i);
    }
    al::daw::Client c;
    const bool effect;
    uint32 told = 0;
    double saidValue[PARAMS] = {-1, -1, -1, -1};
    float scratch[2][al::daw::MAX_BLOCK];
};
}  // namespace

BEGIN_FACTORY_DEF("Fortuan", "https://github.com/Fortuan421/Fortuan", "")
    DEF_CLASS2(INLINE_UID(0x466F7274, 0x75616E42, 0x72696467, 0x65000001), PClassInfo::kManyInstances, kVstAudioEffectClass, "Fortuan Bridge", 0,
               "Instrument|Network", "1.0.0", kVstVersionString, Bridge::instrument)
    DEF_CLASS2(INLINE_UID(0x466F7274, 0x75616E42, 0x72696467, 0x65000002), PClassInfo::kManyInstances, kVstAudioEffectClass, "Fortuan Bridge FX", 0,
               "Fx|Network", "1.0.0", kVstVersionString, Bridge::audioEffect)
END_FACTORY
