// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A pretend ASIO driver for asio_check: a card with a cable from its outputs to its inputs. It keeps time with a thread of its own
// and is strict: it counts every call that comes on another thread than the one that made it.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include "../third_party/asio/iasiodrv.h"
#include "asio_fake.h"
#include <chrono>
#include <cstring>
#include <deque>
#include <thread>

static FakeAsio gF[2];
static ASIOCallbacks* gCb = nullptr;
static int bytesOf(int t) { switch (t) { case 0: case 16: return 2; case 1: case 17: return 3; case 20: return 8; default: return 4; } }

struct Fake final : IASIO {
    std::atomic<ULONG> refs{1}; FakeAsio& f; GUID cls; DWORD tid = GetCurrentThreadId();
    std::thread t; std::atomic<bool> run{false}, ready{false}; int block = 0; bool timeInfo = false;
    struct Ch { bool in; int num; std::vector<unsigned char> b[2]; }; std::vector<Ch> ch;
    ASIOCallbacks cb{};
    Fake(FakeAsio& x, REFCLSID c) : f(x), cls(c) { f.loads++; f.live++; }
    ~Fake() { stop(); f.live--; }
    void here() { if (GetCurrentThreadId() != tid) f.wrongThread++; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (IsEqualGUID(id, cls) || IsEqualGUID(id, IID_IUnknown)) { *p = this; AddRef(); return S_OK; }
        *p = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG r = --refs; if (!r) delete this; return r; }
    ASIOBool init(void* w) override { here(); return f.there && !f.noInit && w ? ASIOTrue : ASIOFalse; }
    void getDriverName(char* n) override { strcpy(n, "Fake"); }
    ASIOInt32 getDriverVersion() override { return 1; }
    void getErrorMessage(char* s) override { strcpy(s, f.there ? "" : "no card"); }
    ASIOError start() override {
        here(); f.starts++;
        if (f.hangMs) Sleep((DWORD)f.hangMs.load());
        if (ch.empty()) return ASE_InvalidMode;
        run = true; t = std::thread([this] { loop(); });
        if (f.resetAtStart) cb.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
        return ASE_OK;
    }
    ASIOError stop() override { here(); run = false; if (t.joinable()) t.join(); return ASE_OK; }
    ASIOError getChannels(ASIOInt32* i, ASIOInt32* o) override { here(); *i = f.ins; *o = f.outs; return ASE_OK; }
    ASIOError getLatencies(ASIOInt32* i, ASIOInt32* o) override { here(); if (ch.empty()) return ASE_NotPresent; *i = block; *o = block * (ready ? 1 : 2); return ASE_OK; }
    ASIOError getBufferSize(ASIOInt32* a, ASIOInt32* b, ASIOInt32* p, ASIOInt32* g) override { here(); *a = f.mn; *b = f.mx; *p = f.pref; *g = f.step; return ASE_OK; }
    ASIOError canSampleRate(ASIOSampleRate r) override { here(); return r == 44100 || r == 48000 || r == 96000 ? ASE_OK : ASE_NoClock; }
    ASIOError getSampleRate(ASIOSampleRate* r) override { here(); *r = f.rate; return ASE_OK; }
    ASIOError setSampleRate(ASIOSampleRate r) override { here(); if (f.externalClock) return ASE_InvalidMode; if (canSampleRate(r) != ASE_OK) return ASE_NoClock; f.rate = r; return ASE_OK; }
    ASIOError getClockSources(ASIOClockSource*, ASIOInt32* n) override { *n = 0; return ASE_OK; }
    ASIOError setClockSource(ASIOInt32) override { return ASE_OK; }
    ASIOError getSamplePosition(ASIOSamples*, ASIOTimeStamp*) override { return ASE_SPNotAdvancing; }
    ASIOError getChannelInfo(ASIOChannelInfo* i) override { here(); i->type = f.type; i->isActive = ASIOTrue; i->channelGroup = 0; strcpy(i->name, "ch"); return ASE_OK; }
    ASIOError createBuffers(ASIOBufferInfo* b, ASIOInt32 n, ASIOInt32 size, ASIOCallbacks* c) override {
        here(); if (!ch.empty() || size < f.mn || size > f.mx) return ASE_InvalidMode;
        block = size; cb = *c; gCb = &cb; ch.resize((size_t)n); f.creates++;
        for (int k = 0; k < n; k++) for (int h = 0; h < 2; h++) {
            ch[(size_t)k].in = b[k].isInput; ch[(size_t)k].num = b[k].channelNum;
            ch[(size_t)k].b[h].assign((size_t)(size * bytesOf(f.type)), 0xCD); b[k].buffers[h] = ch[(size_t)k].b[h].data();
        }
        timeInfo = cb.asioMessage(kAsioSelectorSupported, kAsioSupportsTimeInfo, nullptr, nullptr) == 1 && cb.asioMessage(kAsioSupportsTimeInfo, 0, nullptr, nullptr) == 1;
        ready = false; return ASE_OK;
    }
    ASIOError disposeBuffers() override { here(); if (run) f.wrongThread++; ch.clear(); gCb = nullptr; return ASE_OK; }
    ASIOError controlPanel() override { here(); f.panels++; return ASE_OK; }
    ASIOError future(ASIOInt32, void*) override { return ASE_NotPresent; }
    ASIOError outputReady() override { ready = true; return ASE_OK; }   // from the sound's thread too
    void loop() {
        // what the host writes in turn k sounds from turn k+1 on and is in the input of turn k+2: one block out, one block in
        std::deque<std::vector<unsigned char>> cable[2]; const size_t n = (size_t)(block * bytesOf(f.type));
        for (auto& c : cable) for (int i = 0; i < 2; i++) c.push_back(std::vector<unsigned char>(n, 0));
        auto next = std::chrono::steady_clock::now(); uint64_t pos = 0;
        for (int half = 0; run; half ^= 1) {
            next += std::chrono::nanoseconds((int64_t)(1e9 * block / f.rate));
            if (std::chrono::steady_clock::now() < next) std::this_thread::sleep_until(next); else f.late++;
            if (f.silent || !f.there) continue;
            for (auto& c : ch) if (c.in) { if (c.num < 2) memcpy(c.b[half].data(), cable[c.num].front().data(), n); else memset(c.b[half].data(), 0, n); }
            for (auto& c : cable) c.pop_front();
            if (timeInfo) { ASIOTime t{}; t.timeInfo.flags = kSamplePositionValid | kSampleRateValid; t.timeInfo.samplePosition.hi = (ASIOUInt32)(pos >> 32); t.timeInfo.samplePosition.lo = (ASIOUInt32)pos; t.timeInfo.sampleRate = f.rate; cb.bufferSwitchTimeInfo(&t, half, ASIOTrue); }
            else cb.bufferSwitch(half, ASIOTrue);
            pos += (uint64_t)block;
            std::lock_guard<std::mutex> g(f.m);
            for (auto& c : ch) if (!c.in && c.num < 2) { cable[c.num].push_back(c.b[half]); if (f.heard[c.num].size() < 40000000) f.heard[c.num].insert(f.heard[c.num].end(), c.b[half].begin(), c.b[half].end()); }
        }
    }
};
static void tell(int what) {
    if (!gCb) return;
    if (what == 0) gCb->asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
    if (what == 1) gCb->sampleRateDidChange(0);
    if (what == 2) gCb->asioMessage(kAsioLatenciesChanged, 0, nullptr, nullptr);
}
static CLSID clsOf(const wchar_t* s) { CLSID c{}; CLSIDFromString(s, &c); return c; }
struct Factory final : IClassFactory {
    int which; explicit Factory(int w) : which(w) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override { if (IsEqualGUID(id, IID_IClassFactory) || IsEqualGUID(id, IID_IUnknown)) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown*, REFIID id, void** p) override { Fake* f = new Fake(gF[which], clsOf(which ? FAKE_CLSID_B : FAKE_CLSID_A)); const HRESULT h = f->QueryInterface(id, p); f->Release(); return h; }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};
extern "C" __declspec(dllexport) HRESULT STDMETHODCALLTYPE DllGetClassObject(REFCLSID c, REFIID id, void** p) {
    static Factory a(0), b(1);
    return IsEqualGUID(c, clsOf(FAKE_CLSID_A)) ? a.QueryInterface(id, p) : IsEqualGUID(c, clsOf(FAKE_CLSID_B)) ? b.QueryInterface(id, p) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" __declspec(dllexport) HRESULT STDMETHODCALLTYPE DllCanUnloadNow() { return S_FALSE; }
extern "C" __declspec(dllexport) FakeAsio* fakeAsio(int which) { gF[which].tell = tell; return &gF[which]; }
#endif
