// What IOCycleUsage gives on a real Mac, measured (idea 4 of "Shortest paths in Fortuan"). macOS only, needs no engine.
//   clang++ -std=c++17 -O2 cycle_usage.cpp -framework CoreAudio -framework CoreFoundation -o cycle_usage
//   ./cycle_usage list
//   ./cycle_usage run --uid UID [--buffers 64,128] [--usages 1,.5] [--work .0] [--secs 4] [--busy] [--loop]
// lead: from the moment macOS calls us to the moment the first sample of that block is due at the device. A key pressed after the
// call waits for the next block, so a shorter lead is a shorter way for every key. Silent, unless --loop.
// --loop: the device has inputs that hear its outputs (a cable, a virtual device): chirps at random "presses", timed as they return.
// --work: the part of a block our callback is kept busy, as an engine would be. --busy: also on a device another program uses.
#include <CoreAudio/CoreAudio.h>
#include <CoreAudio/HostTime.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

static AudioObjectPropertyAddress at(AudioObjectPropertySelector s, AudioObjectPropertyScope c = kAudioObjectPropertyScopeGlobal) { return {s, c, 0}; }
template <class T> static bool get(AudioObjectID o, AudioObjectPropertyAddress a, T& v) { UInt32 n = sizeof v; return AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, &v) == noErr; }
template <class T> static bool put(AudioObjectID o, AudioObjectPropertyAddress a, T v) { return AudioObjectSetPropertyData(o, &a, 0, nullptr, sizeof v, &v) == noErr; }
static std::string text(AudioObjectID o, AudioObjectPropertySelector s) {
    CFStringRef r = nullptr; if (!get(o, at(s), r) || !r) return "";
    char b[512] = ""; CFStringGetCString(r, b, sizeof b, kCFStringEncodingUTF8); CFRelease(r); return b;
}
static std::vector<AudioObjectID> list(AudioObjectID o, AudioObjectPropertyAddress a) {
    UInt32 n = 0; if (AudioObjectGetPropertyDataSize(o, &a, 0, nullptr, &n) != noErr) return {};
    std::vector<AudioObjectID> v(n / sizeof(AudioObjectID)); if (!v.empty()) AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, v.data()); v.resize(n / sizeof(AudioObjectID)); return v;
}
static int channels(AudioObjectID d, AudioObjectPropertyScope c) {
    auto a = at(kAudioDevicePropertyStreamConfiguration, c); UInt32 n = 0; if (AudioObjectGetPropertyDataSize(d, &a, 0, nullptr, &n) != noErr || !n) return 0;
    std::vector<char> b(n); if (AudioObjectGetPropertyData(d, &a, 0, nullptr, &n, b.data()) != noErr) return 0;
    auto* l = (AudioBufferList*)b.data(); int k = 0; for (UInt32 i = 0; i < l->mNumberBuffers; i++) k += (int)l->mBuffers[i].mNumberChannels; return k;
}
static bool running(AudioObjectID d) { UInt32 r = 0; return get(d, at(kAudioDevicePropertyDeviceIsRunningSomewhere), r) && r; }

struct Press { uint64_t ns; };
struct Run {
    double rate = 48000, work = 0; UInt32 buffer = 0; bool loop = false;
    std::vector<double> lead, lag; size_t leads = 0, lags = 0;   // ms, reserved before the start
    std::atomic<int> overloads{0}; int skips = 0; double next = -1; UInt64 hostNext = 0;
    std::atomic<uint64_t> press{0};               // a key that waits, host ns
    std::vector<float> chirp, heard; size_t heardN = 0; uint64_t heard0 = 0; long play = -1;
    std::vector<uint64_t> pressed; size_t taken = 0;
};
static std::vector<float> chirpAt(double rate) {   // as RoundTrip in np_sound.h
    std::vector<float> p((size_t)(.008 * rate));
    for (size_t i = 0; i < p.size(); i++) { const double t = i / rate, w = .5 - .5 * std::cos(2 * M_PI * i / (double)p.size()); p[i] = (float)(.35 * w * std::sin(2 * M_PI * (1500 * t + 4500 * t * t / .016))); }
    return p;
}
static OSStatus overloaded(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* c) { ((Run*)c)->overloads++; return noErr; }
static OSStatus proc(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* inT, AudioBufferList* out, const AudioTimeStamp* outT, void* ctx) {
    Run& r = *(Run*)ctx; const UInt64 now = AudioGetCurrentHostTime(); const uint64_t ns = AudioConvertHostTimeToNanos(now);
    if (out) for (UInt32 b = 0; b < out->mNumberBuffers; b++) if (out->mBuffers[b].mData) memset(out->mBuffers[b].mData, 0, out->mBuffers[b].mDataByteSize);
    if (outT && (outT->mFlags & kAudioTimeStampHostTimeValid) && r.leads < r.lead.size()) r.lead[r.leads++] = ((double)AudioConvertHostTimeToNanos(outT->mHostTime) - (double)ns) * 1e-6;
    if (inT && in && in->mNumberBuffers && (inT->mFlags & kAudioTimeStampHostTimeValid) && r.lags < r.lag.size()) r.lag[r.lags++] = ((double)ns - (double)AudioConvertHostTimeToNanos(inT->mHostTime)) * 1e-6;
    if (outT && (outT->mFlags & kAudioTimeStampSampleTimeValid)) { if (r.next >= 0 && std::fabs(outT->mSampleTime - r.next) > .5) r.skips++; r.next = outT->mSampleTime + r.buffer; }
    if (r.loop && in && in->mNumberBuffers && in->mBuffers[0].mData && inT) {
        const AudioBuffer& b = in->mBuffers[0]; const UInt32 n = b.mDataByteSize / (4 * b.mNumberChannels); const float* x = (const float*)b.mData;
        if (!r.heardN) r.heard0 = AudioConvertHostTimeToNanos(inT->mHostTime);
        for (UInt32 i = 0; i < n && r.heardN < r.heard.size(); i++) r.heard[r.heardN++] = x[i * b.mNumberChannels];
    }
    if (r.loop && out && out->mNumberBuffers && out->mBuffers[0].mData) {
        if (const uint64_t p = r.press.exchange(0)) { if (r.taken < r.pressed.size()) r.pressed[r.taken++] = p; r.play = 0; }
        AudioBuffer& b = out->mBuffers[0]; const UInt32 n = b.mDataByteSize / (4 * b.mNumberChannels); float* y = (float*)b.mData;
        for (UInt32 i = 0; i < n && r.play >= 0; i++) { for (UInt32 c = 0; c < b.mNumberChannels; c++) y[i * b.mNumberChannels + c] = r.chirp[(size_t)r.play]; if (++r.play >= (long)r.chirp.size()) r.play = -1; }
    }
    if (r.work > 0) { const uint64_t till = ns + (uint64_t)(r.work * r.buffer / r.rate * 1e9); while (AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()) < till) {} }
    return noErr;
}
static double pct(std::vector<double> v, double p) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(p * v.size()))]; }
static std::vector<double> numbers(const std::string& s) { std::vector<double> v; const char* p = s.c_str(); while (*p) { char* e; v.push_back(strtod(p, &e)); if (e == p) break; p = *e == ',' ? e + 1 : e; } return v; }

int main(int c, char** v) {
    std::string mode = c > 1 ? v[1] : "list", uid, buffers = "64,128,256", usages = "1,.75,.5,.35,.25"; double work = 0, secs = 4; bool busy = false, loop = false;
    for (int i = 2; i < c; i++) {
        const std::string a = v[i]; auto val = [&] { return std::string(i + 1 < c ? v[++i] : ""); };
        if (a == "--uid") uid = val(); else if (a == "--buffers") buffers = val(); else if (a == "--usages") usages = val();
        else if (a == "--work") work = atof(val().c_str()); else if (a == "--secs") secs = atof(val().c_str()); else if (a == "--busy") busy = true; else if (a == "--loop") loop = true;
    }
    AudioObjectID def = 0; get(kAudioObjectSystemObject, at(kAudioHardwarePropertyDefaultOutputDevice), def);
    AudioObjectID dev = 0;
    for (AudioObjectID d : list(kAudioObjectSystemObject, at(kAudioHardwarePropertyDevices))) {
        const std::string u = text(d, kAudioDevicePropertyDeviceUID); if (!uid.empty() && u == uid) dev = d;
        if (mode != "list") continue;
        UInt32 t = 0, L = 0, S = 0, B = 0; get(d, at(kAudioDevicePropertyTransportType), t); get(d, at(kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput), L);
        get(d, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput), S); get(d, at(kAudioDevicePropertyBufferFrameSize), B);
        Float32 us = -1; get(d, at(kAudioDevicePropertyIOCycleUsage), us); Float64 r = 0; get(d, at(kAudioDevicePropertyNominalSampleRate), r);
        printf("%s | uid %s | in %d out %d | %.0f Hz | transport %c%c%c%c | latency %u safety %u buffer %u | cycle usage %.2f | %s%s\n", text(d, kAudioObjectPropertyName).c_str(), u.c_str(),
               channels(d, kAudioObjectPropertyScopeInput), channels(d, kAudioObjectPropertyScopeOutput), r, (int)(t >> 24) & 255, (int)(t >> 16) & 255, (int)(t >> 8) & 255, (int)t & 255, L, S, B, us, running(d) ? "in use" : "idle", d == def ? ", default output" : "");
    }
    if (mode == "list") return 0;
    if (!dev) { printf("no device with that uid\n"); return 2; }
    if (running(dev) && !busy) { printf("another program uses this device now: not touched\n"); return 3; }
    CFRunLoopRef none = nullptr; auto rl = at(kAudioHardwarePropertyRunLoop); AudioObjectSetPropertyData(kAudioObjectSystemObject, &rl, 0, nullptr, sizeof none, &none);
    UInt32 was = 512; get(dev, at(kAudioDevicePropertyBufferFrameSize), was);
    UInt32 safety = 0; get(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput), safety);
    printf("%s, safety offset %u, our callback busy %.0f %% of a block\n buffer usage(asked/kept) | lead ms: median  1%%  99%% | blocks overloads skips | input lag%s\n", text(dev, kAudioObjectPropertyName).c_str(), safety, work * 100, loop ? " | press to return ms: median 5% 95% (found of pressed)" : "");
    for (double b : numbers(buffers)) for (double u : numbers(usages)) {
        Run r; r.work = work; r.loop = loop; get(dev, at(kAudioDevicePropertyNominalSampleRate), r.rate);
        put(dev, at(kAudioDevicePropertyBufferFrameSize), (UInt32)b); get(dev, at(kAudioDevicePropertyBufferFrameSize), r.buffer);
        const bool took = put(dev, at(kAudioDevicePropertyIOCycleUsage), (Float32)u); Float32 kept = -1; get(dev, at(kAudioDevicePropertyIOCycleUsage), kept);
        r.lead.resize((size_t)((secs + 2) * r.rate / std::max<UInt32>(1, r.buffer))); r.lag = r.lead; r.chirp = chirpAt(r.rate); r.heard.assign(loop ? (size_t)(secs * r.rate) : 0, 0.f); r.pressed.assign(1000, 0);
        AudioDeviceIOProcID id = nullptr; if (AudioDeviceCreateIOProcID(dev, proc, &r, &id) != noErr) { printf("no IOProc\n"); return 4; }
        auto ov = at(kAudioDeviceProcessorOverload); AudioObjectAddPropertyListener(dev, &ov, overloaded, &r);
        if (AudioDeviceStart(dev, id) != noErr) { printf("does not start\n"); return 5; }
        usleep(300000); r.overloads = 0; r.skips = 0;
        if (loop) { std::mt19937 g(7); std::uniform_int_distribution<int> w(60000, 90000); const uint64_t end = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()) + (uint64_t)((secs - .6) * 1e9); while (AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()) < end) { usleep((useconds_t)w(g)); r.press = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()); } usleep(300000); }
        else usleep((useconds_t)(secs * 1e6));
        AudioDeviceStop(dev, id); usleep(50000); const int over = r.overloads; AudioObjectRemovePropertyListener(dev, &ov, overloaded, &r); AudioDeviceDestroyIOProcID(dev, id);
        std::vector<double> l(r.lead.begin() + std::min<size_t>(r.leads, 20), r.lead.begin() + r.leads);
        printf(" %6u  %.2f/%.2f%s | %7.3f %7.3f %7.3f | %6zu %4d %4d", r.buffer, u, kept, took ? "" : " refused", pct(l, .5), pct(l, .01), pct(l, .99), r.leads, over, r.skips);
        if (r.lags > 20) printf(" | %7.3f", pct(std::vector<double>(r.lag.begin() + 20, r.lag.begin() + r.lags), .5));
        if (loop) {
            std::vector<double> ms;
            for (size_t k = 0; k < r.taken; k++) {
                const long a = (long)(((double)r.pressed[k] - (double)r.heard0) * 1e-9 * r.rate); double best = 0; long bi = -1;
                for (long i = std::max(0L, a - (long)(.002 * r.rate)); i < a + (long)(.05 * r.rate) && i + (long)r.chirp.size() < (long)r.heardN; i++) { double s = 0; for (size_t j = 0; j < r.chirp.size(); j++) s += (double)r.heard[(size_t)i + j] * r.chirp[j]; if (s > best) { best = s; bi = i; } }
                double e = 0; for (float x : r.chirp) e += (double)x * x;
                if (bi >= 0 && best > .2 * e) ms.push_back((bi - ((double)r.pressed[k] - (double)r.heard0) * 1e-9 * r.rate) / r.rate * 1000);
            }
            printf(" | %7.3f %7.3f %7.3f (%zu of %zu)", pct(ms, .5), pct(ms, .05), pct(ms, .95), ms.size(), r.taken);
        }
        printf("\n"); fflush(stdout);
    }
    {   // changed while it runs, 20 times: does a block get lost?
        Run r; get(dev, at(kAudioDevicePropertyNominalSampleRate), r.rate); put(dev, at(kAudioDevicePropertyBufferFrameSize), (UInt32)128); get(dev, at(kAudioDevicePropertyBufferFrameSize), r.buffer);
        AudioDeviceIOProcID id = nullptr; auto ov = at(kAudioDeviceProcessorOverload); AudioDeviceCreateIOProcID(dev, proc, &r, &id); AudioObjectAddPropertyListener(dev, &ov, overloaded, &r); AudioDeviceStart(dev, id);
        usleep(300000); r.skips = 0; r.overloads = 0; for (int k = 0; k < 20; k++) { put(dev, at(kAudioDevicePropertyIOCycleUsage), (Float32)(k & 1 ? 1 : .5)); usleep(100000); }
        AudioDeviceStop(dev, id); usleep(50000); AudioObjectRemovePropertyListener(dev, &ov, overloaded, &r); AudioDeviceDestroyIOProcID(dev, id);
        printf(" changed 20 times while it ran: %d overloads, %d skips\n", (int)r.overloads, r.skips);
    }
    put(dev, at(kAudioDevicePropertyIOCycleUsage), (Float32)1); put(dev, at(kAudioDevicePropertyBufferFrameSize), was);
    return 0;
}
