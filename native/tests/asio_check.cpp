// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The ASIO side of the device layer (common/asio_host.cpp) against a pretend driver (asio_fake.cpp): list, open, bits, delays, sizes,
// rates, resets, unplug, hang. The registry entries it needs are its own and go again at the end; HKLM needs an administrator.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "../common/asio_host.h"
#include "asio_fake.h"
using namespace al;

static int gOk = 0, gFail = 0;
static void said(bool ok, const std::string& t) { (ok ? gOk : gFail)++; printf("%s %s\n", ok ? "ok  " : "FAIL", t.c_str()); fflush(stdout); }
#define check(cond, text) do { const bool ok_ = (cond); said(ok_, text); } while (0)   // the text after the condition: it may show what that left
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static bool until(int ms, const std::function<bool()>& f) { for (int i = 0; i < ms / 5; i++) { if (f()) return true; nap(5); } return f(); }

static std::wstring dllPath() { wchar_t p[1024]; GetModuleFileNameW(nullptr, p, 1024); std::wstring s = p; s = s.substr(0, s.rfind(L'\\') + 1); return GetFileAttributesW((s + L"asio_fake.dll").c_str()) != INVALID_FILE_ATTRIBUTES ? s + L"asio_fake.dll" : s + L"libasio_fake.dll"; }
static bool put(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& v) {
    HKEY k; if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    const bool ok = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)) == ERROR_SUCCESS; RegCloseKey(k); return ok;
}
static const wchar_t* const kCls[] = {FAKE_CLSID_A, FAKE_CLSID_B, FAKE_CLSID_C};
static const wchar_t* const kName[] = {L"Fortuan Check One", L"Fortuan Check Two ASIO", L"Fortuan Check Gone"};
static bool enter(bool on) {
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        const std::wstring c = std::wstring(L"Software\\Classes\\CLSID\\") + kCls[i], a = std::wstring(L"SOFTWARE\\ASIO\\") + kName[i];
        if (!on) { RegDeleteTreeW(HKEY_LOCAL_MACHINE, c.c_str()); RegDeleteTreeW(HKEY_LOCAL_MACHINE, a.c_str()); continue; }
        ok = put(HKEY_LOCAL_MACHINE, c + L"\\InprocServer32", nullptr, i == 2 ? L"C:\\nowhere\\gone.dll" : dllPath()) && put(HKEY_LOCAL_MACHINE, c + L"\\InprocServer32", L"ThreadingModel", L"Apartment") &&
             put(HKEY_LOCAL_MACHINE, a, L"CLSID", kCls[i]) && put(HKEY_LOCAL_MACHINE, a, L"Description", kName[i]) && ok;
    }
    return ok;
}

static std::mutex gM; static std::string gNews;
static void onNews(void*, const char* w, uint32_t) { std::lock_guard<std::mutex> g(gM); gNews += std::string(w) + " "; }
static bool news(const char* w) { std::lock_guard<std::mutex> g(gM); return gNews.find(w) != std::string::npos; }
static void noNews() { std::lock_guard<std::mutex> g(gM); gNews.clear(); }

// plays a numbered signal: sample i is (i mod 2^20 + 1) / 2^23 left, the same negative right: exact in 24 bits and in float
struct Play { std::atomic<bool> alive{true}; std::atomic<int> after{0}; std::atomic<uint64_t> n{0}; std::atomic<int> slowMs{0}; bool smallest = false; };
static float value(uint64_t i, bool smallest) { return smallest ? (float)(i % 30000 + 1) / 32768.f : (float)(i % 1048576 + 1) / 8388608.f; }
static void fill(void* u, float** o, int, int frames) {
    Play* p = (Play*)u; if (!p->alive) p->after++;
    uint64_t i = p->n; for (int k = 0; k < frames; k++, i++) { o[0][k] = value(i, p->smallest); o[1][k] = -o[0][k]; } p->n = i;
    if (p->slowMs) nap(p->slowMs);
}
// listens to it: how many samples ago what comes in was played
struct Hear { Play* p; std::atomic<int64_t> delay{-1}; std::atomic<int> bad{0}, blocks{0}, channels{0}; };
static void hear(void* u, const float* const* in, int ch, int frames) {   // called before fill() of the same block
    Hear* h = (Hear*)u; h->blocks++; h->channels = ch; if (ch < 1) return;
    for (int k = 0; k < frames; k++) {
        if (in[0][k] <= 0) continue;
        const int64_t v = std::llround((double)in[0][k] * (h->p->smallest ? 32768 : 8388608)) - 1, d = (int64_t)((h->p->n + (uint64_t)k) % (h->p->smallest ? 30000 : 1048576)) - v;
        if (h->delay >= 0 && d != h->delay && d > 0) h->bad++;
        h->delay = d;
    }
}
static double sampleOf(const unsigned char* p, int t) {
    auto le = [&](int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << (8 * i); return (int32_t)(v << (32 - 8 * n)); };
    switch (t) {
        case 16: return le(2) / 2147483648.0; case 17: return le(3) / 2147483648.0; case 18: return le(4) / 2147483648.0;
        case 19: { float f; memcpy(&f, p, 4); return f; } case 20: { double d; memcpy(&d, p, 8); return d; }
        case 27: return le(4) / 8388608.0; case 2: { const unsigned char b[4] = {p[3], p[2], p[1], p[0]}; p = b; return le(4) / 2147483648.0; }
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "clean") { enter(false); return 0; }
    if (argc > 1 && std::string(argv[1]) == "enter") { enter(true); return 0; }   // for tools/native-lab/engine_asio_test.py
    if (argc > 1 && std::string(argv[1]) == "marked") {   // a second run after a crash: the driver is listed and left alone at first
        const std::string uid = "asio:{5A0F4210-0001-4A51-8000-0000000000A1}"; bool listed = false;
        for (auto& d : listDevices()) if (d.uid == uid) listed = true;
        const bool left = deviceByUid(uid) == 0; HKEY k; bool still = false;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Fortuan", 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) { still = RegQueryValueExW(k, L"AsioStarting", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; RegCloseKey(k); }
        return (listed ? 0 : 1) + (left ? 0 : 2) + (still ? 4 : 0);
    }
    if (!enter(true)) { enter(false); printf("FAIL the check cannot write HKLM\\SOFTWARE\\ASIO (it needs an administrator)\n"); return 1; }
    const HMODULE dll = LoadLibraryW(dllPath().c_str());
    auto get = dll ? (FakeAsio * (*)(int)) (void*)GetProcAddress(dll, "fakeAsio") : nullptr;
    if (!get) { enter(false); printf("FAIL asio_fake.dll is not beside the check\n"); return 1; }
    FakeAsio &A = *get(0), &B = *get(1);
    Watcher w; w.start(onNews, nullptr);
    uint32_t a = 0, b = 0, c = 0;
    for (auto& d : listDevices()) { if (d.name == "Fortuan Check One ASIO") a = d.id; if (d.name == "Fortuan Check Two ASIO") b = d.id; if (d.name.find("Gone") != std::string::npos) c = d.id; }
    check(a && b && !c, "both drivers are in the list by name, one without its file is not");
    check(A.loads == 0 && B.loads == 0, "the list loads no driver");
    const std::string uid = "asio:{5A0F4210-0001-4A51-8000-0000000000A1}";
    check(deviceByUid(uid) == a, "a driver is found by its uid");
    DeviceInfo d = deviceInfo(a);
    check(d.outChannels == 6 && d.inChannels == 4 && d.rate == 48000 && d.rates.size() == 3 && d.buffer == 128 && d.bufferMin == 32 && d.bufferMax == 1024 && d.transport == "ASIO", "its channels, rates and sizes: " + d.physicalFormat);
    check(deviceJson(d).find("\"backend\":\"asio\"") != std::string::npos, "the list says ASIO");
    std::string err; uint32_t now = 0; double r = 0;
    Play p; OutputStream o; w.watchDevice(a);
    check(setDeviceBuffer(a, 64, now, err) && now == 64 && !setDeviceBuffer(a, 100, now, err) && now == 128 && setDeviceBuffer(a, 64, now, err), "sizes in powers of two: 100 gives the nearest, 128");
    check(o.start(a, fill, &p, err) && until(2000, [&] { return o.callbacks > 200; }), "it plays: " + err);
    check(o.minFrames == 64 && o.maxFrames == 64 && A.creates == 1, "blocks of 64");
    d = deviceInfo(a); check(d.latency == 0 && d.buffer == 64, "its delay is one block, " + std::to_string(d.latency) + " + " + std::to_string(d.buffer));
    {   // an input joins while it plays
        Hear h{&p}; InputStream in; const uint64_t was = o.callbacks;
        check(in.start(a, hear, &h, err) && until(2000, [&] { return h.blocks > 100 && h.delay > 0; }), "its input opens: " + err);
        check(A.creates == 1 && A.starts == 1 && o.callbacks > was && o.clockSkips == 0, "without a break in the sound");
        check(in.channels == 4 && in.rate == 48000 && in.latencyFrames == 64, "four channels, a delay of 64");
        check(h.delay == (int64_t)(d.latency + d.buffer + in.latencyFrames) && h.bad == 0, "out and back in takes what the driver says, sample for sample: " + std::to_string(h.delay.load()));
        check(setDeviceBuffer(a, 256, now, err) && o.start(a, fill, &p, err) && until(2000, [&] { return o.maxFrames == 256; }), "another size at the next start");
        h.delay = -1; const int hb = h.blocks; check(until(2000, [&] { return h.blocks > hb + 20; }) && in.latencyFrames == 256, "the input goes on with it");
        nap(100); check(h.delay == 512, "and stays in time: " + std::to_string(h.delay.load()));
        noNews(); A.pref = 512; until(6000, [&] { return o.maxFrames == 256; }); A.tell.load()(0);   // the driver's own window
        check(until(4000, [&] { return news("buffer") && o.maxFrames == 512; }) && deviceInfo(a).buffer == 512, "a size chosen in the driver's window is taken over: " + std::to_string(deviceInfo(a).buffer));
        noNews(); A.rate = 44100; A.tell.load()(1);
        check(until(2000, [&] { return news("rate"); }) && deviceInfo(a).rate == 44100 && in.rate == 44100, "a rate changed by the card is said");
        o.stop(); const int hb2 = h.blocks; check(until(2000, [&] { return h.blocks > hb2 + 5; }), "the input goes on when the output stops");
        in.stop(); const int hb3 = h.blocks; nap(60); check(h.blocks == hb3, "and stops when it is stopped");
        A.pref = 128;
    }
    check(setDeviceRate(a, 96000, r, err) && r == 96000 && !setDeviceRate(a, 192000, r, err) && r == 96000, "96 kHz is set, 192 is refused: " + err);
    A.externalClock = true; err.clear(); check(!setDeviceRate(a, 48000, r, err) && r == 96000, "with an external clock the rate stays: " + err);
    A.externalClock = false; setDeviceRate(a, 48000, r, err);
    {   // upsampled: the card at 96 kHz, the engine at 48 (Settings > Audio), the input brought back
        setDeviceRate(a, 96000, r, err); setDeviceBuffer(a, 128, now, err);
        { std::lock_guard<std::mutex> g(A.m); A.heard[0].clear(); A.heard[1].clear(); }
        Play q; o.up.ask(2, dsp::HqPreset::reference); o.minFrames = 0xffffffffu; o.maxFrames = 0; o.callbacks = 0; err.clear();
        check(o.start(a, fill, &q, err) && o.up.on() && until(2000, [&] { return o.callbacks > 50; }), "upsampled twice it plays: " + err);
        check(o.minFrames == 64 && o.maxFrames == 64, "the engine renders half the card's 128: " + std::to_string(o.maxFrames.load()));
        Hear h{&q}; InputStream in; in.down.ask(2, 48000);
        check(in.start(a, hear, &h, err) && until(2000, [&] { return h.blocks > 20; }) && in.rate == 48000 && in.down.on() && in.latencyFrames == 100, "its input comes in at 48 kHz, later by the filter: " + std::to_string(in.latencyFrames));
        const uint64_t f0 = in.framesTotal, c0 = in.callbacks; nap(100); in.stop(); o.stop();
        check(c0 && f0 == c0 * 64, "64 frames a block");
        std::lock_guard<std::mutex> g(A.m); double top = 0; const size_t n = A.heard[0].size() / 4;   // 32-bit integer
        for (size_t i = 0; i < n; i++) top = std::max(top, std::fabs(sampleOf(&A.heard[0][i * 4], 18)));
        check(top > 0.0001, "and the card gets sound: " + std::to_string(top));
    }
    o.up.ask(1, dsp::HqPreset::reference); setDeviceRate(a, 48000, r, err); setDeviceBuffer(a, 64, now, err);
    // every sample format, bit for bit
    for (int t : {16, 17, 18, 19, 20, 27, 2}) {
        A.type = t; { std::lock_guard<std::mutex> g(A.m); A.heard[0].clear(); A.heard[1].clear(); }
        Play q; q.smallest = t == 16; setDeviceBuffer(a, 128, now, err);
        Hear h{&q}; InputStream in; const bool on = o.start(a, fill, &q, err) && in.start(a, hear, &h, err);
        nap(300); in.stop(); o.stop();
        std::lock_guard<std::mutex> g(A.m); const size_t B1 = t == 16 ? 2 : t == 17 ? 3 : t == 20 ? 8 : 4, n = std::min<size_t>(A.heard[0].size() / B1, q.n);   // after the stop comes silence
        size_t wrong = 0; for (size_t i = 0; i < n; i++) if (sampleOf(&A.heard[0][i * B1], t) != value(i, q.smallest) || sampleOf(&A.heard[1][i * B1], t) != -value(i, q.smallest)) wrong++;
        check(on && n > 5000 && wrong == 0 && h.delay > 0 && h.bad == 0, "format " + std::to_string(t) + " (" + deviceInfo(a).physicalFormat + "): " + std::to_string(n) + " samples, " + std::to_string(wrong) + " wrong; in again " + (h.bad ? "wrong" : "right"));
    }
    A.type = 18; check(until(5000, [&] { return A.live == 0; }), "a driver that nobody uses is given back after a moment");
    {   // nothing is called after stop() came back
        int late = 0; for (int i = 0; i < 40; i++) { Play q; if (!o.start(a, fill, &q, err)) late += 100; nap(3); o.stop(); q.alive = false; nap(2); late += q.after; }
        check(late == 0, "40 starts and stops: nothing plays after a stop");
    }
    {   // the computer is too slow
        Play q; o.start(a, fill, &q, err); nap(50); o.overloads = 0; q.slowMs = 8; nap(100); q.slowMs = 0; nap(20);
        check(o.overloads > 0, "a block that comes too late counts as a dropout: " + std::to_string(o.overloads.load())); o.stop();
    }
    {   // two drivers
        Play q; Hear h{&q}; InputStream in; w.watchDevice(b); uint32_t bb = deviceByUid("asio:{5A0F4210-0001-4A51-8000-0000000000B1}");
        o.start(a, fill, &q, err); err.clear();
        check(bb == b && !in.start(b, hear, &h, err) && o.running, "another ASIO card records only when it plays: " + err);
        check(in.start(a, hear, &h, err) && (o.stop(), o.start(b, fill, &q, err)) && until(2000, [&] { return B.creates == 1 && h.blocks > 20; }) && in.dev == b, "the output changes to another card, its input comes along: " + err);
        in.stop(); o.stop(); w.watchDevice(a);
    }
    check(asio::panel(a, err) && until(3000, [&] { return A.panels == 1; }), "the driver's own window opens");
    {   // unplugged and back
        Play q; noNews(); check(o.start(a, fill, &q, err), "it plays again"); nap(50);
        A.there = false; check(until(12000, [&] { return news("devices"); }) && !deviceThere(a) && deviceByUid(uid) == 0, "an unplugged card is out of the list");
        o.stop(); err.clear(); check(!o.start(a, fill, &q, err) && !err.empty(), "and does not open: " + err);
        noNews(); A.there = true; PostMessageW(FindWindowW(L"FortuanAsio", nullptr), WM_DEVICECHANGE, 7, 0);
        check(until(6000, [&] { return news("devices"); }) && deviceByUid(uid) == a && o.start(a, fill, &q, err) && until(2000, [&] { return o.callbacks > 0; }), "plugged in again it is back and plays");
        A.silent = true; const uint64_t cb = o.callbacks; nap(2300); A.silent = false;
        check(until(4000, [&] { return o.callbacks > cb + 20; }) && deviceThere(a), "a driver that falls silent, as after sleep, is started again"); o.stop();
    }
    {   // a driver that asks for a reset at every start
        Play q; A.resetAtStart = true; const int s0 = A.starts; o.start(a, fill, &q, err); nap(1500); const int s = A.starts; nap(500);
        check(A.starts == s && o.running, "a driver that asks for a restart every time gets only a few: " + std::to_string(s - s0)); A.resetAtStart = false; o.stop();
    }
    {   // a driver that hangs
        until(5000, [&] { return A.live == 0; }); Play q; A.hangMs = 3000; asio::patience() = 1000; const auto t0 = std::chrono::steady_clock::now(); err.clear();
        const bool on = o.start(a, fill, &q, err); const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); A.hangMs = 0;
        check(!on && sec < 2.5, "a driver that hangs gives an error after " + std::to_string((int)sec) + " s: " + err); q.alive = false;
        nap(4500); asio::patience() = 15000; err.clear(); Play q2;
        check(q.after == 0 && o.start(a, fill, &q2, err) && until(2000, [&] { return o.callbacks > 0; }), "once it answers it plays again: " + err); o.stop();
    }
    {
        put(HKEY_CURRENT_USER, L"Software\\Fortuan", L"AsioStarting", L"asio:" + std::wstring(FAKE_CLSID_A));
        wchar_t me[1024]; GetModuleFileNameW(nullptr, me, 1024); std::wstring line = L"\"" + std::wstring(me) + L"\" marked";
        STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; DWORD code = 99;
        if (CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { WaitForSingleObject(pi.hProcess, 30000); GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
        check(code == 0, "a driver that crashed Fortuan is listed, but not opened by itself at the next start (" + std::to_string(code) + ")");
    }
    check(A.wrongThread == 0 && B.wrongThread == 0, "every call came on the driver's own thread");
    w.stop(); check(A.live == 0 && B.live == 0, "at the end the drivers are given back");
    enter(false);
    printf("asio_check: %d ok, %d failed\n", gOk, gFail); return gFail ? 1 : 0;
}
#else
int main() { return 0; }
#endif
